    uint8_t active_ingress_interface_id_ = 1;
    static constexpr size_t kMaxTokenPlaintextLen = reticulum::kReticulumMtu;
    static constexpr size_t kMaxPropagationTransients = 32;
    runtime::PropagationClient propagation_client_;
    bool incomingCustodyCurrent(const runtime::IncomingReceipt&);
    bool* active_incoming_receipt_failed_ = nullptr;
    void processPropagationSyncResponse(LinkSession&);
    bool sendPropagationSyncRequest(LinkSession&, runtime::PropagationSyncStage,
        const runtime::PropagationIdList*, const runtime::PropagationHaveList*, bool);
    bool acceptPropagatedDelivery(const uint8_t*, size_t, uint8_t* = nullptr,
        bool* = nullptr, runtime::ConsumerAdmissionScope* = nullptr);
    bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t)
    {
        throw std::runtime_error("unexpected propagation receive");
    }
    void localDestinationHash(LocalDestinationKind kind, uint8_t* output) const
    {
        if (kind != LocalDestinationKind::Delivery)
            throw std::runtime_error("unexpected non-delivery destination resolution");
        std::memcpy(output, identity_.destinationHash(), 16);
    }
    bool isLocalDestinationHash(const uint8_t*, LocalDestinationKind*) const;
    bool handleDataPacket(const uint8_t*, size_t, const reticulum::ParsedPacket&);
    bool sendProofForPacket(const uint8_t*, size_t);
    bool acceptVerifiedEnvelope(const uint8_t*, size_t, const uint8_t*, size_t,
                                uint8_t* = nullptr, bool* = nullptr, LinkSession* = nullptr);
    void commitIncomingText(const MeshIncomingText&, bool);
    void commitIncomingText(const MeshIncomingText&, IncomingDeliveryAcceptance);
    runtime::IncomingReceiptLedger<24> incoming_receipts_;
    const runtime::IncomingReceiptTransport* active_incoming_receipt_ = nullptr;
    uint32_t incoming_receipt_retry_ms_ = 0;
    bool incoming_receipt_retry_started_ = false;
    bool sendProofForPacketHash(const uint8_t*, uint8_t);
    bool sendLinkPacketProofHash(LinkSession&, const uint8_t*);
    void releaseIncomingReceipt(const runtime::IncomingReceipt&);
    void pumpIncomingReceipts(bool = false);
    runtime::IncomingReceiptLedger<24>::Reservation reserveIncomingReceipt(
        const MeshIncomingText&, const uint8_t*, const uint8_t*, LinkSession*);
    bool acceptEnvelopeWithReceipt(const runtime::IncomingReceiptTransport&,
                                   const uint8_t*, size_t, const uint8_t*, size_t,
                                   uint8_t* = nullptr, bool* = nullptr, LinkSession* = nullptr);
    using LinkCloseReason = runtime::LinkCloseReason;
    bool handleLinkDataPacket(LinkSession&, const uint8_t*, size_t, const reticulum::ParsedPacket&);
    bool sendLinkPacketProof(LinkSession&, const uint8_t*, size_t);
    PeerInfo* rememberPeerIdentity(const uint8_t*)
    {
        throw std::runtime_error("unexpected Link identify");
    }
    template <typename... Args>
    bool handleLxstPacket(Args&&...)
    {
        throw std::runtime_error("unexpected call payload");
    }
    template <typename... Args>
    bool handlePropagationRequest(Args&&...)
    {
        throw std::runtime_error("unexpected propagation request");
    }
    template <typename... Args>
    bool sendLinkResponse(Args&&...)
    {
        throw std::runtime_error("unexpected Link request");
    }
    void closeLinkSession(LinkSession&, LinkCloseReason = LinkCloseReason::LocalClose);
    bool sendLinkKeepaliveAck(LinkSession&)
    {
        throw std::runtime_error("unexpected Link keepalive");
    }
#if !defined(G03_RESOURCE_ENTRY)
    template <typename... Args>
    bool handleLinkResourceAdvertisement(Args&&...)
    {
        throw std::runtime_error("unexpected resource advertisement");
    }
#else
    using LinkResourceTransfer = runtime::LinkResourceTransfer;
    bool handleLinkResourceAdvertisement(LinkSession&, const uint8_t*, size_t);
    bool requestNextResourceWindow(LinkSession&, LinkResourceTransfer&);
    bool handleLinkResourceHashmapUpdate(LinkSession&, const uint8_t*, size_t);
    bool handleLinkResourcePart(LinkSession&, const reticulum::ParsedPacket&);
    struct PendingNomadPageRequest {};
    PendingNomadPageRequest* findPendingNomadPageRequestById(const uint8_t*, const uint8_t*, size_t)
    {
        throw std::runtime_error("unexpected Nomad resource");
    }
    template <typename... Args>
    void updateNomadPageProgress(Args&&...)
    {
        throw std::runtime_error("unexpected Nomad resource progress");
    }
#endif
    template <typename... Args>
    bool handleLinkResourceRequest(Args&&...)
    {
        throw std::runtime_error("unexpected resource request");
    }
#if !defined(G03_RESOURCE_ENTRY)
    template <typename... Args>
    bool handleLinkResourceHashmapUpdate(Args&&...)
    {
        throw std::runtime_error("unexpected resource hashmap");
    }
    template <typename... Args>
    bool handleLinkResourcePart(Args&&...)
    {
        throw std::runtime_error("unexpected resource part");
    }
#endif
