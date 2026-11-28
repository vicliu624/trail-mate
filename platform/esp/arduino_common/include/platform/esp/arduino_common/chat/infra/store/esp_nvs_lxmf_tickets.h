#pragma once

#include "chat/ports/i_lxmf_ticket_provider.h"
#include <cstddef>

namespace chat::infra
{
// A single runtime-owned private provider. Only serviceOne()/stop() perform
// NVS I/O, on the existing storage task. Mesh admission/result methods never do.
class EspNvsLxmfTickets final : public ILxmfTicketProvider
{
  public:
    enum class State : uint8_t
    {
        Initializing,
        Ready,
        Failed,
        Stopped
    };
    struct Options
    {
        double (*utc_seconds)(void*) noexcept = nullptr;
        void* clock_context = nullptr;
        void (*notify)(void*) noexcept = nullptr;
        void* notify_context = nullptr;
    };
    static constexpr size_t kArenaBytes = 2048;
    static constexpr size_t kRequestDepth = 2;
    static constexpr size_t kResultDepth = 2;
    static constexpr size_t kSlots = 16;
    static constexpr size_t kRecordBytes = 64;
    static constexpr int kCapacity = -0x7501;
    static constexpr int kCorrupt = -0x7502;
    static constexpr int kDuplicate = -0x7503;
    static constexpr int kStopped = -0x7504;

    EspNvsLxmfTickets(uint64_t generation, Options);
    // Runtime lifetime exceeds the owner task. Non-static users must stop the
    // storage lane before destruction; destruction never moves I/O to callers.
    ~EspNvsLxmfTickets() override;
    EspNvsLxmfTickets(const EspNvsLxmfTickets&) = delete;
    EspNvsLxmfTickets& operator=(const EspNvsLxmfTickets&) = delete;

    LxmfTicketAdmission remember(const LxmfDeliveryTicket&, LxmfTicketRequestBinding) override;
    LxmfTicketAdmission recall(const LxmfTicketKey&, LxmfTicketRequestBinding) override;
    bool takeResult(LxmfTicketResult&) override;
    bool advanceGeneration(uint64_t generation) override;
    uint64_t generation() const;
    State state() const;
    // Dispatch guard: requestStop closes admission before owner I/O completes.
    bool accepting() const;
    // Actionable work only: a full result ring parks until takeResult wakes it.
    bool pending() const;
    bool serviceOne();
    // Admission-only, nonblocking. The storage owner subsequently calls stop()
    // after its current step, closes any handle, and publishes the true result.
    void requestStop();
    void stop();
    void resume();
    static size_t fixedStateBytes() noexcept;

  private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    alignas(16) unsigned char arena_[kArenaBytes];
};
} // namespace chat::infra
