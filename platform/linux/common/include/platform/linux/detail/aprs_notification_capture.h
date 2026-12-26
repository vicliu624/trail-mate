#pragma once
#include "platform/linux/detail/aprs_capture_retention.h"
#include "radio_aprs/radio_adapter.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <utility>

namespace platform::linux_runtime::detail
{
// Single-owner worker component. Admission copies bytes; callbacks never do IO.
class Capture final : public radio_link::IRadioDiagnosticSink
{
    struct Chunk
    {
        radio_link::SessionToken session = 0;
        std::uint64_t sequence = 0, time = 0;
        std::array<std::uint8_t, 512> bytes{};
        std::size_t size = 0;
    };
    std::array<Chunk, 64> queue_{};
    std::size_t head_ = 0, count_ = 0, written_ = 0;
    std::uint64_t lost_ = 0;
    std::size_t limit_;
    CaptureRetention retention_;
    bool stopped_ = false;
    std::array<char, 1280> output_{};
    std::ofstream stream_;

  public:
    std::string path;
    explicit Capture(std::string value, std::size_t limit = CaptureRetention::kFileBytes) : limit_(limit), retention_(value, limit), path(std::move(value)) {}
    std::uint64_t lost() const { return lost_; }
    bool tryRecord(const radio_link::DiagnosticChunkView& v) override
    {
        if (stopped_ || count_ == queue_.size() || v.bytes.size > 512 || (v.bytes.size && !v.bytes.data) || written_ >= limit_) return false;
        auto& c = queue_[(head_ + count_) % queue_.size()];
        c.session = v.session;
        c.sequence = v.sequence;
        c.time = v.captured_at_us;
        c.size = v.bytes.size;
        if (c.size) std::copy_n(v.bytes.data, c.size, c.bytes.data());
        ++count_;
        return true;
    }
    void drain()
    {
        if (!count_) return;
        if (!stopped_ && !stream_.is_open())
        {
            const auto retention = retention_.step();
            if (retention == CaptureRetention::Result::Pending) return;
            if (retention == CaptureRetention::Result::Failed) stopped_ = true;
        }
        if (!stopped_ && !stream_.is_open())
        {
            stream_.open(path, std::ios::out | std::ios::app | std::ios::binary);
            if (!stream_) stopped_ = true;
            else
            {
                const auto position = stream_.tellp();
                if (position < 0) stopped_ = true;
                else written_ = static_cast<std::size_t>(position);
            }
        }
        for (unsigned n = 0; n < 4 && count_; ++n)
        {
            const auto& c = queue_[head_];
            if (!stopped_)
            {
                const int prefix = std::snprintf(output_.data(), output_.size(),
                                                 "{\"session\":%llu,\"sequence\":%llu,\"captured_at_us\":%llu,\"characteristic\":\"FFF3\",\"hex\":\"",
                                                 static_cast<unsigned long long>(c.session), static_cast<unsigned long long>(c.sequence), static_cast<unsigned long long>(c.time));
                const auto size = prefix > 0 ? static_cast<std::size_t>(prefix) + c.size * 2 + 3 : output_.size() + 1;
                if (size > output_.size() || written_ > limit_ || size > limit_ - written_)
                {
                    stopped_ = true;
                }
                else
                {
                    std::size_t at = static_cast<std::size_t>(prefix);
                    const char* digits = "0123456789abcdef";
                    for (std::size_t i = 0; i < c.size; ++i)
                    {
                        output_[at++] = digits[c.bytes[i] >> 4];
                        output_[at++] = digits[c.bytes[i] & 15];
                    }
                    output_[at++] = '"';
                    output_[at++] = '}';
                    output_[at++] = '\n';
                    stream_.write(output_.data(), static_cast<std::streamsize>(at));
                    stream_.flush();
                    if (stream_) written_ += at;
                    else stopped_ = true;
                }
            }
            if (stopped_) ++lost_;
            head_ = (head_ + 1) % queue_.size();
            --count_;
        }
    }
    void finish()
    {
        while (count_) drain();
    }
};
} // namespace platform::linux_runtime::detail
