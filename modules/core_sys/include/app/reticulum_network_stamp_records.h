#pragma once

#include "app/tms_config_codec.h"
#include "chat/domain/reticulum_network_stamp_config.h"
#include <cstring>

namespace app::tms
{
// Independently versioned optional section. Any present field requires the
// entire section; its scalar mask never shares the legacy network's 58 bits.
class ReticulumNetworkStampRecords
{
    using Config = chat::reticulum::NetworkStampConfig;
    struct BooleanField
    {
        const char* key;
        bool Config::*member;
    };
    struct CostField
    {
        const char* key;
        uint16_t Config::*member;
        uint16_t maximum;
    };
    inline static constexpr BooleanField kBooleans[] = {
        {"rt.net.stamps.checking_enabled", &Config::checking_enabled},
        {"rt.net.stamps.enforce_announces", &Config::enforce_announces},
        {"rt.net.stamps.enforce_path_requests", &Config::enforce_path_requests},
        {"rt.net.stamps.enforce_link_requests", &Config::enforce_link_requests},
        {"rt.net.stamps.stamp_destinations", &Config::stamp_destinations},
        {"rt.net.stamps.stamp_path_requests", &Config::stamp_path_requests},
        {"rt.net.stamps.stamp_link_requests", &Config::stamp_link_requests},
        {"rt.net.stamps.always_stamp_link_requests", &Config::always_stamp_link_requests},
    };
    inline static constexpr CostField kCosts[] = {
        {"rt.net.stamps.destination_cost_fp", &Config::destination_cost_fp, 25600},
        {"rt.net.stamps.destination_value_fp", &Config::destination_value_fp, 25600},
        {"rt.net.stamps.path_request_cost_fp", &Config::path_request_cost_fp, 25600},
        {"rt.net.stamps.path_request_value_fp", &Config::path_request_value_fp, 25600},
        {"rt.net.stamps.link_request_cost_fp", &Config::link_request_cost_fp, 10240},
    };
    static constexpr uint16_t kRequired = (1U << 14U) - 1U;
    Config& config_;
    uint16_t& seen_;

    bool mark_once(unsigned index)
    {
        const uint16_t bit = static_cast<uint16_t>(1U << index);
        if (seen_ & bit) return false;
        seen_ |= bit;
        return true;
    }

  public:
    ReticulumNetworkStampRecords(Config& config, uint16_t& seen) : config_(config), seen_(seen) {}
    RecordConsumeResult consume(const RecordReader& reader)
    {
        constexpr char prefix[] = "rt.net.stamps.";
        if (std::strncmp(reader.key(), prefix, sizeof(prefix) - 1U)) return RecordConsumeResult::Unhandled;
        if (!std::strcmp(reader.key(), "rt.net.stamps.version"))
        {
            uint16_t version = 0;
            return mark_once(0) && reader.u16(&version) && version == 1 ? RecordConsumeResult::Accepted : RecordConsumeResult::Invalid;
        }
        unsigned index = 1;
        for (const auto& field : kBooleans)
        {
            if (!std::strcmp(reader.key(), field.key))
                return mark_once(index) && reader.boolean(&(config_.*field.member)) ? RecordConsumeResult::Accepted : RecordConsumeResult::Invalid;
            ++index;
        }
        for (const auto& field : kCosts)
        {
            if (!std::strcmp(reader.key(), field.key))
                return mark_once(index) && reader.u16(&(config_.*field.member), field.maximum) ? RecordConsumeResult::Accepted : RecordConsumeResult::Invalid;
            ++index;
        }
        return RecordConsumeResult::Invalid;
    }
    bool valid_records()
    {
        if (!seen_)
        {
            config_ = Config{}; // Explicit old-document migration profile.
            return true;
        }
        return seen_ == kRequired && config_.valid();
    }
    bool write(RecordWriter& writer) const
    {
        if (!config_.valid() || !writer.u16("rt.net.stamps.version", 1)) return false;
        for (const auto& field : kBooleans)
            if (!writer.boolean(field.key, config_.*field.member)) return false;
        for (const auto& field : kCosts)
            if (!writer.u16(field.key, config_.*field.member)) return false;
        return true;
    }
};
} // namespace app::tms
