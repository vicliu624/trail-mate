int pnMain(size_t failure)
{
    std::string key_hex, response_hex, operation;
    if (!(std::cin >> key_hex >> response_hex >> operation)) return 2;
    const auto key = decodeHex(key_hex), response = decodeHex(response_hex);
    if (key.size() != 64) return 2;
    injection::fail = failure;
    unsigned queued = 0, deletion_requests = 0;
    size_t pending_deliveries = 0, haves = 0, pending_requests = 0;
    chat::lxmf::runtime::PropagationSyncStage stage;
    {
        chat::lxmf::LxmfAdapter adapter;
        uint8_t source[16], identity_hash[32], name[10];
        chat::reticulum::fullHash(key.data(), key.size(), identity_hash);
        chat::reticulum::computeNameHash("lxmf", "delivery", name);
        chat::reticulum::computeDestinationHash(name, identity_hash, source);
        std::memcpy(adapter.author.destination_hash, source, 16);
        std::memcpy(adapter.author.identity_hash, identity_hash, 16);
        std::memcpy(adapter.author.sig_pub, key.data() + 32, 32);
        adapter.author.node_id = chat::reticulum::nodeIdFromDestinationHash(source);
        adapter.destination_registry_.upsertDestination(source) = adapter.author;
        chat::lxmf::runtime::LinkSession session;
        session.destination = chat::lxmf::runtime::LocalDestinationKind::Propagation;
        session.state = chat::lxmf::runtime::LinkState::Active;
        session.incarnation = 1;
        session.link_id[0] = 0x33;
        const uint8_t request_id[16] = {1};
        auto* pending = adapter.link_manager_.queuePendingRequest(session, request_id, 16, millis(), true);
        if (!pending) return 3;
        chat::lxmf::runtime::ResourceStorage<uint8_t> storage;
        chat::lxmf::runtime::ResourceAdmissionLease owner;
        if (!storage.assign(response.data(), response.data() + response.size()) ||
            !owner.acquire(session.link_id, response.size() + 1, 0) ||
            !adapter.link_manager_.markPendingResourceResponseReady(session, request_id, 16,
                std::move(storage), 0, response.size(), std::move(owner))) return 3;
        adapter.propagation_client_.markSyncRequestSent(request_id, chat::lxmf::runtime::PropagationSyncStage::Downloading);
        injection::active = true;
        adapter.processPropagationSyncResponse(session);
        injection::active = false;
        queued = adapter.text_receive_queue_.size();
        chat::MeshIncomingText incoming;
        if (operation == "persist" || operation == "reject")
        {
            while (adapter.text_receive_queue_.pop(&incoming))
                adapter.propagation_client_.noteDeliveryCommit(incoming.reticulum_lxmf_hash,
                    operation == "persist", adapter.currentTimestampSeconds(), 64);
            adapter.processPropagationSyncResponse(session);
        }
        stage = adapter.propagation_client_.syncStage();
        pending_deliveries = adapter.propagation_client_.pendingDeliveryCount();
        haves = adapter.propagation_client_.syncHaveCount();
        deletion_requests = adapter.deletion_requests;
        pending_requests = adapter.link_manager_.pendingRequestCount(session);
    }
    std::cout << queued << ' ' << static_cast<unsigned>(stage) << ' ' << pending_deliveries << ' '
              << haves << ' ' << deletion_requests << ' ' << pending_requests << ' '
              << injection::calls << ' ' << injection::live_bytes << ' ' << injection::peak_bytes << ' '
              << chat::lxmf::runtime::ResourceAdmissionLease::reservedBytes() << '\n';
    return 0;
}
