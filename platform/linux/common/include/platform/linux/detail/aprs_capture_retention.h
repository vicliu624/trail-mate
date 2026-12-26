#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace platform::linux_runtime::detail
{
// One worker owns a capture directory. Keep the current boot and at most one
// previous regular capture, without collecting a directory-sized path vector.
class CaptureRetention
{
  public:
    // Match the existing Linux packet-log file budget; two files total.
    static constexpr std::size_t kFileBytes = 2 * 1024 * 1024;
    enum class Result
    {
        Pending,
        Ready,
        Failed
    };

  private:
    std::filesystem::path current_, previous_;
    std::filesystem::file_time_type previous_time_{};
    std::filesystem::directory_iterator iterator_;
    std::size_t limit_;
    Result result_;
    bool started_ = false;

    static bool managed(std::string_view name)
    {
        constexpr std::string_view prefix = "notifications-", suffix = ".jsonl";
        if (name.size() <= prefix.size() + suffix.size() ||
            name.substr(0, prefix.size()) != prefix || name.substr(name.size() - suffix.size()) != suffix) return false;
        for (const char c : name.substr(prefix.size(), name.size() - prefix.size() - suffix.size()))
            if (c < '0' || c > '9') return false;
        return true;
    }
    Result fail()
    {
        iterator_ = {};
        return result_ = Result::Failed;
    }

  public:
    CaptureRetention(std::string path, std::size_t limit) : current_(std::move(path)), limit_(limit),
                                                            result_(managed(current_.filename().string()) ? Result::Pending : Result::Ready) {}
    Result step()
    {
        if (result_ != Result::Pending) return result_;
        std::error_code error;
        if (!started_)
        {
            // Never append through a managed capture filename's symlink.
            const auto status = std::filesystem::symlink_status(current_, error);
            if (error && error != std::errc::no_such_file_or_directory) return fail();
            if (!error && std::filesystem::exists(status) && !std::filesystem::is_regular_file(status)) return fail();
            if (!error && std::filesystem::is_regular_file(status))
            {
                const auto bytes = std::filesystem::file_size(current_, error);
                if (error || bytes > limit_) return fail();
            }
            error.clear();
            auto parent = current_.parent_path();
            if (parent.empty()) parent = ".";
            iterator_ = std::filesystem::directory_iterator(parent, error);
            if (error) return fail();
            started_ = true;
        }
        // This includes unrelated entries, so a large directory cannot turn one
        // ordinary worker tick into an unbounded scan. No IO occurs on admission.
        for (unsigned inspected = 0; inspected < 16 && iterator_ != std::filesystem::directory_iterator{}; ++inspected)
        {
            const auto entry = *iterator_;
            iterator_.increment(error);
            if (error) return fail();
            if (entry.path().filename() == current_.filename() || !managed(entry.path().filename().string())) continue;
            const auto status = entry.symlink_status(error);
            if (error) return fail();
            // Directories, symlinks and names outside the exact capture grammar
            // are not ours to remove. In particular, do not follow old symlinks.
            if (!std::filesystem::is_regular_file(status)) continue;
            const auto bytes = entry.file_size(error);
            if (error) return fail();
            bool keep = false;
            std::filesystem::file_time_type time{};
            if (bytes <= limit_)
            {
                time = entry.last_write_time(error);
                if (error) return fail();
                keep = previous_.empty() || time > previous_time_ ||
                       (time == previous_time_ && entry.path().filename() > previous_.filename());
            }
            const auto retired = keep ? previous_ : entry.path();
            if (!retired.empty())
            {
                std::filesystem::remove(retired, error);
                if (error) return fail();
            }
            if (keep)
            {
                previous_ = entry.path();
                previous_time_ = time;
            }
        }
        if (iterator_ == std::filesystem::directory_iterator{})
        {
            iterator_ = {};
            result_ = Result::Ready;
        }
        return result_;
    }
};
} // namespace platform::linux_runtime::detail
