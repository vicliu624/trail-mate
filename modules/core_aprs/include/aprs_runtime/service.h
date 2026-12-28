#pragma once

#include "aprs_runtime/local_fix.h"
#include "radio_aprs/aprs_service.h"
#include <memory>

namespace aprs::runtime
{
// Durable journal boundary. append assigns a persistent, nonzero local ID.
// Success means committed to stable storage; failed writes publish no record.
class IJournal
{
  public:
    virtual ~IJournal() = default;
    // When requested, derive the on-air number from the same durable ID as
    // the initial record. Never expose an unnumbered intermediate message.
    virtual radio_link::Error append(MessageView& message, bool allocate_aprs_id = false) = 0;
    static radio_link::Error prepareAppend(MessageView& candidate, LocalMessageId id, bool allocate_aprs_id)
    {
        if (!id) return radio_link::Error::InvalidInput;
        if (allocate_aprs_id)
        {
            if (!candidate.outgoing) return radio_link::Error::InvalidInput;
            if (id >= 60466176) return radio_link::Error::NoCapacity; // 36^5
            auto value = id;
            for (int i = 4; i >= 0; --i)
            {
                candidate.aprs_message_id.bytes[i] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[value % 36];
                value /= 36;
            }
            candidate.aprs_message_id.size = 5;
        }
        candidate.local_id = id;
        return radio_link::Error::None;
    }
    virtual radio_link::Error replace(const MessageView& message) = 0;
    // Single-owner initialization queries counts before allocating its final
    // containers. recent() returns the newest min(capacity, messages) records
    // in journal order; neither query mutates the journal.
    virtual radio_link::Error sizes(std::size_t& messages, std::size_t& contacts) const = 0;
    virtual radio_link::Error recent(MessageView* out, std::size_t capacity, std::size_t& written) const = 0;
    virtual radio_link::Error contacts(communication::ContactView*, std::size_t, std::size_t& written) const
    {
        written = 0;
        return radio_link::Error::None;
    }
    virtual radio_link::Error saveContact(const communication::ContactView&) { return radio_link::Error::Unsupported; }
};

// Single owner core. Linux composition serializes worker/UI commands and
// publishes caller-owned snapshots; neither BLE callbacks nor UI touch stores.
class Service final : public IAprsService
{
  public:
    Service(radio_link::IRadioPacketPort& radio, radio_link::IRadioClock& clock,
            IAprsSettingsStore& settings, IJournal& journal);
    ~Service() override;
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;
    // Worker thread only. Fired once for a newly committed inbound text.
    // All arguments are borrowed until return. The observer must not reenter
    // the service, perform I/O or outlive its context.
    using IncomingObserver = void (*)(void*, const MessageView&, const Settings&,
                                      const communication::ContactView*, std::size_t);
    void setIncomingObserver(IncomingObserver observer, void* context);
    radio_link::Error initialize();
    void tick(std::uint16_t budget = 32);
    void observeLocalFix(const communication::PositionView& fix);
    void observeLocalFix(const LocalFix& fix);
    void snapshot(Snapshot& out) const override;
    radio_link::Error messages(const communication::ConversationKey&, PageRequest, MessageView*, std::size_t, PageResult&) const override;
    radio_link::Error conversations(PageRequest, ConversationView*, std::size_t, PageResult&) const override;
    radio_link::Error contacts(PageRequest, communication::ContactView*, std::size_t, PageResult&) const override;
    radio_link::Error stations(PageRequest, communication::PositionView*, std::size_t, PageResult&) const override;
    radio_link::Error settings(Settings&, std::uint64_t&) const override;
    radio_link::SubmitResult requestMessage(const MessageRequest&) override;
    // Single owner path. Returns the local commit identity independently of
    // the lossy asynchronous transport progress stream.
    radio_link::SubmitResult submitMessage(const MessageRequest&, LocalMessageId& committed);
    radio_link::SubmitResult requestContactUpdate(radio_link::RequestId, const communication::ContactView&) override;
    radio_link::SubmitResult requestMarkRead(radio_link::RequestId, const communication::ConversationKey&, LocalMessageId through = UINT64_MAX) override;
    radio_link::SubmitResult cancelMessage(radio_link::RequestId, LocalMessageId) override;
    radio_link::SubmitResult requestBeacon(radio_link::RequestId) override;
    radio_link::Error validateSettings(const Settings&, SettingsIssue&) const override;
    radio_link::SubmitResult requestSettingsReplace(radio_link::RequestId, std::uint64_t, const Settings&) override;
    bool pollEvent(Event&) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace aprs::runtime
