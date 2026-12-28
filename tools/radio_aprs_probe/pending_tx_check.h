#pragma once

// Private-bus-only diagnostic. A fake peer holds the TX WriteValue reply.
bool pendingTransmissionCheck(LinuxAprsRuntime& runtime)
{
    ::aprs::Settings config;
    std::uint64_t revision = 0;
    runtime.settings(config, revision);
    config.radio_tx_permitted = true;
    if (runtime.requestSettingsReplace(601, revision, config).admission == Admission::Rejected || !committed(runtime, 601)) return false;
    ::aprs::MessageRequest request;
    request.request = 602;
    text(request.recipient.callsign, "BI8TCX");
    request.recipient.ssid = 15;
    text(request.text, "PRIVATE PAUSE TX TEST");
    request.request_ack = false;
    if (runtime.requestMessage(request).admission == Admission::Rejected) return false;
    if (!wait([&]
              {
        std::ifstream input(runtime.diagnosticPath());
        const std::string log((std::istreambuf_iterator<char>(input)), {});
        return log.find("54582048454c44") != std::string::npos; },
              8)) return false;
    // Toggle only the retry policy with a held TX, then check that applying
    // either preference kept the original connection and outstanding write.
    Snapshot before;
    runtime.snapshotRadio(before);
    // Discovery can still label the radio snapshot Scanning while the
    // connected adapter is already delivering frames. Check the data path.
    ::aprs::Snapshot service;
    runtime.snapshot(service);
    if (!before.session || before.rx_frames < 2 || !service.radio_ready) return false;
    for (bool reconnect : {false, true})
    {
        RadioLinkSettings settings;
        runtime.radioSettings(settings, revision);
        if (!settings.enabled || !settings.peer.selected || settings.reconnect_selected_peer == reconnect) return false;
        settings.reconnect_selected_peer = reconnect;
        const RequestId id = reconnect ? 606 : 605;
        if (runtime.replaceRadioSettings(id, revision, settings).admission == Admission::Rejected || !committed(runtime, id)) return false;
        const auto previous_revision = revision;
        runtime.radioSettings(settings, revision);
        if (revision <= previous_revision || settings.reconnect_selected_peer != reconnect) return false;
        Snapshot current;
        runtime.snapshotRadio(current);
        runtime.snapshot(service);
        if (current.session != before.session || current.rx_frames < before.rx_frames || !service.radio_ready) return false;
    }
    std::cout << "PENDING_TX reconnect_off_on_same_session=1" << std::endl;
    runtime.setSuspended(AprsSuspendSource::Maintenance, true);
    bool unknown = false;
    if (!wait([&]
              {
        ::aprs::Event e;
        while (runtime.pollEvent(e))
            if (const auto* change = std::get_if<::aprs::MessageStateChanged>(&e.value))
                if (change->request == 602) unknown = unknown || change->state == ::aprs::MessageState::OutcomeUnknown;
        Snapshot s;
        runtime.snapshotRadio(s);
        return unknown && s.phase == Phase::Suspended; },
              8)) return false;
    runtime.settings(config, revision);
    config.radio_tx_permitted = false;
    if (runtime.requestSettingsReplace(603, revision, config).admission == Admission::Rejected || !committed(runtime, 603)) return false;
    runtime.setSuspended(AprsSuspendSource::Maintenance, false);
    if (!wait([&]
              { Snapshot s; runtime.snapshotRadio(s); return s.phase == Phase::Receiving && s.rx_frames >= 4; },
              8)) return false;
    if (!wait([&]
              {
        std::ifstream input(runtime.diagnosticPath());
        const std::string log((std::istreambuf_iterator<char>(input)), {});
        return log.find("4c4154452054582052454345495054") != std::string::npos; },
              8)) return false;
    // The marker follows both late replies. A command completion is a worker
    // barrier before reading the retained delivery state.
    runtime.settings(config, revision);
    if (runtime.requestSettingsReplace(604, revision, config).admission == Admission::Rejected || !committed(runtime, 604)) return false;
    const communication::ConversationKey conversation{
        {communication::Protocol::Aprs, config.local_station},
        {communication::Protocol::Aprs, request.recipient}};
    std::array<::aprs::MessageView, 16> messages{};
    ::aprs::PageResult page;
    if (runtime.messages(conversation, {0, 16}, messages.data(), messages.size(), page) != Error::None) return false;
    bool retained = false;
    for (std::size_t i = 0; i < page.written; ++i)
        if (messages[i].outgoing && std::string_view(messages[i].text.bytes.data(), messages[i].text.size) == "PRIVATE PAUSE TX TEST")
            retained = messages[i].state == ::aprs::MessageState::OutcomeUnknown;
    if (!retained) return false;
    std::cout << "PENDING_TX outcome_unknown=1 retained_after_resume=1 rx=4 late_local_receipts_ignored=1" << std::endl;
    return true;
}
