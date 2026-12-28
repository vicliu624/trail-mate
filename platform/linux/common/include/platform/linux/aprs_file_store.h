#pragma once

#include "aprs_runtime/service.h"
#include <memory>
#include <string>

namespace platform::linux_runtime
{
// One process owns a directory lock. Versioned explicit little-endian records;
// file fsync + atomic replacement + directory fsync precede successful commit.
class AprsFileStore final : public aprs::IAprsSettingsStore, public aprs::IRadioSettingsStore, public aprs::runtime::IJournal
{
  public:
    explicit AprsFileStore(std::string directory);
    ~AprsFileStore() override;
    radio_link::Error initialize();
    // Bootstrap only, under the writer lock, before service/radio settings load.
    // Completion receipt is committed after both default settings files.
    radio_link::Error applyFactoryReset(const std::array<std::uint8_t, 16>& token);
    radio_link::Error load(aprs::Settings&, std::uint64_t&) const override;
    radio_link::Error load(radio_link::RadioLinkSettings&, std::uint64_t&) const override;
    radio_link::Error compareExchange(std::uint64_t, const aprs::Settings&, std::uint64_t&) override;
    radio_link::Error compareExchange(std::uint64_t, const radio_link::RadioLinkSettings&, std::uint64_t&) override;
    radio_link::Error append(aprs::MessageView&, bool allocate_aprs_id = false) override;
    radio_link::Error replace(const aprs::MessageView&) override;
    radio_link::Error sizes(std::size_t& messages, std::size_t& contacts) const override;
    radio_link::Error recent(aprs::MessageView*, std::size_t, std::size_t&) const override;
    radio_link::Error contacts(communication::ContactView*, std::size_t, std::size_t&) const override;
    radio_link::Error saveContact(const communication::ContactView&) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace platform::linux_runtime
