int main()
{
    namespace access = platform::ui::wifi_access;
    constexpr auto first = Adapter::kInitialAnnounceDelayMs, retry = Adapter::kPendingAnnounceRetryMs;
    for (unsigned mode = 0; mode < 4; ++mode)
        for (unsigned scenario = 0; scenario < 7; ++scenario)
        {
            Adapter adapter;
            reset(adapter);
            const bool use_auto = (mode & 1) != 0, propagation = (mode & 2) != 0;
            chat::lxmf::rtnet::configuration.propagation.service_enabled = propagation;
            const unsigned target = use_auto ? 16 : 32, purposes = propagation ? 3 : 2;
            uint8_t address[16]{};
            address[15] = 1;
            if (use_auto)
            {
                adapter.interfaces_.tcp_count_ = 0;
                adapter.interfaces_.auto_.upsertPeer(address, 1);
            }
            else
            {
                adapter.interfaces_.tcp_[0].markSocketOnline();
                adapter.interfaces_.tcp_[0].id = 32;
            }
            access::preempt = scenario > 0 && scenario < 6;
            access::exclusive = scenario >= 2 && scenario < 6;
            accept_io = scenario != 6;
            if (scenario == 3)
            {
                if (use_auto) adapter.interfaces_.auto_.sockets_ready_ = false;
                else adapter.interfaces_.tcp_[0].socket_online_ = false;
            }
            for (unsigned index = 0; index < 4; ++index) tick(adapter, first + index * retry, false);
            const unsigned before = count(target);
            access::preempt = access::exclusive = false;
            accept_io = true;
            if (scenario == 3)
            {
                if (use_auto) adapter.interfaces_.auto_.reopenSockets();
                else adapter.interfaces_.tcp_[0].markSocketOnline();
            }
            if (scenario < 4 || scenario == 6) tick(adapter, first + 4 * retry, false);
            const unsigned after = count(target);
            if (scenario == 4) assert(adapter.broadcastSelfIdentity());
            if (scenario == 5) tick(adapter, first + Adapter::kAnnounceIntervalMs, true);
            const char* names[] = {"always_writable_control", "soft_call_writable_control", "exclusive_call_recovery_same_connection",
                                   "offline_then_writable_control", "manual_cycle_after_block_control", "periodic_cycle_after_block_control", "genuine_carrier_failure_stays_bounded"};
            const unsigned failed_limit = propagation ? 15 : 9;
            const bool compatible = scenario == 6                    ? before == 0 && after == 0 && failed_attempts == failed_limit
                                    : scenario < 2                   ? before == purposes && after == purposes
                                    : scenario == 2 || scenario == 3 ? before == 0 && after == purposes
                                                                     : before == 0 && count(target) == purposes;
            std::cout << "CASE " << names[scenario] << ' ' << (use_auto ? "auto" : "tcp") << ' ' << propagation << ' ' << compatible << ' ' << before << ' ' << after << ' ' << count(target) << ' ' << failed_attempts << '\n';
            for (const auto& tx : transmissions)
            {
                std::cout << "PACKET " << unsigned(tx.interface_id) << ' ';
                for (auto byte : tx.wire) std::printf("%02x", byte);
                std::cout << '\n';
            }
        }
}
