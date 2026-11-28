#pragma once
#include "chat/ports/i_lxmf_ticket_provider.h"
#include <cstddef>
#include <filesystem>
#include <memory>

namespace trailmate::linux_app
{
class LinuxSqliteLxmfTickets final : public chat::ILxmfTicketProvider
{
  public:
    static constexpr size_t kQueueDepth = 8;
    enum class State : uint8_t
    {
        Initializing,
        Ready,
        Failed,
        Stopped
    };
    struct Options
    {
        // Fast thread-safe trusted UTC source; <=0/nonfinite means unavailable.
        double (*utc_seconds)(void*) noexcept = nullptr;
        // Must outlive shutdown(); no callback runs after shutdown completes.
        void* clock_context = nullptr;
        unsigned busy_timeout_ms = 100;
    };
    LinuxSqliteLxmfTickets(std::filesystem::path database, uint64_t generation, Options);
    ~LinuxSqliteLxmfTickets() override;
    LinuxSqliteLxmfTickets(const LinuxSqliteLxmfTickets&) = delete;
    LinuxSqliteLxmfTickets& operator=(const LinuxSqliteLxmfTickets&) = delete;
    chat::LxmfTicketAdmission remember(const chat::LxmfDeliveryTicket&, chat::LxmfTicketRequestBinding) override;
    chat::LxmfTicketAdmission recall(const chat::LxmfTicketKey&, chat::LxmfTicketRequestBinding) override;
    bool takeResult(chat::LxmfTicketResult&) override;
    bool advanceGeneration(uint64_t) override;
    State state() const;
    size_t pendingResults() const;
    // Stops admission, drains accepted writes and discards unconsumed results.
    // Storage errors are not converted into successful commits by shutdown.
    void shutdown();
    static size_t fixedStateBytes();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace trailmate::linux_app
