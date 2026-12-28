#pragma once

// Run with a fresh, radio-disabled --ssid-fixture. No real device is used.
bool aprsStationInteractionCheck(ShellSession& shell, CanvasLvglHost& host, const std::string& action)
{
    if (action != "aprs-fixed" && action != "aprs-fixed-reload") return false;
    const char* path = std::getenv("TRAIL_MATE_SETTINGS_ROOT");
    auto* service = ::platform::ui::aprs::service();
    auto* radio = ::platform::ui::aprs::radio();
    ::aprs::Settings saved;
    radio_link::RadioLinkSettings link;
    std::uint64_t revision = 0, radio_revision = 0;
    auto read = [&]
    {
        if (!path || !*path || !radio || !service ||
            service->settings(saved, revision) != radio_link::Error::None || saved.radio_tx_permitted)
            throw std::runtime_error("Fixed station checks require a private RX-only store");
        radio->settings(link, radio_revision);
        if (link.enabled || link.peer.selected) throw std::runtime_error("Radio must be disabled");
    };
    read();
    auto expect_saved = [&]
    {
        read();
        if (saved.position.source != ::aprs::PositionSource::Manual || !saved.position.manual.configured ||
            saved.position.manual.latitude != 25.125 || saved.position.manual.longitude != 102.5 ||
            !saved.beacon.automatic_enabled || saved.beacon.interval_ms != 1800000 || saved.beacon.ambiguity != 2 ||
            saved.beacon.include_motion || saved.beacon.mode != ::aprs::BeaconMode::Timed ||
            saved.beacon.route != ::aprs::Route::Radio || !link.reconnect_selected_peer ||
            saved.local_station.ssid != 7 || !saved.enabled)
            throw std::runtime_error("Station settings did not survive save/reload");
    };
    if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("No APRS settings");
    auto* root = lv_obj_get_child(lv_screen_active(), -1);
    auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
    {
        if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
        if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
        for (auto i = lv_obj_get_child_count(object); i > 0; --i)
            if (auto* found = self(self, lv_obj_get_child(object, i - 1), text)) return found;
        return nullptr;
    };
    auto tick = [&]
    { tick_for(shell, host, std::chrono::milliseconds(175)); };
    auto required = [&](const char* key)
    {
        auto* object = find(find, root, ::ui::i18n::tr(key));
        if (!object) throw std::runtime_error(std::string("Missing fixed station control: ") + key);
        return object;
    };
    auto click = [&](const char* key)
    {
        auto* control = lv_obj_get_parent(required(key));
        lv_group_focus_obj(control);
        lv_obj_send_event(control, LV_EVENT_CLICKED, nullptr);
        tick();
    };
    auto key = [&](InputKey code)
    { press(shell, code); tick(); };
    auto capture = [&](const char* filename)
    {
        render_now(host);
        capture_current(host, path, filename);
    };
    auto number = [&](const char* name, const char* value)
    {
        click(name);
        auto* field = lv_group_get_focused(lv_group_get_default());
        if (!field || !lv_obj_check_type(field, &lv_textarea_class)) throw std::runtime_error("Expected numeric editor");
        lv_textarea_set_text(field, value);
        click("Save");
    };
    tick();
    if (action == "aprs-fixed-reload")
    {
        expect_saved();
        click("Beacon");
        required("RF transmit off");
        return true;
    }
    if (saved.position.manual.configured || saved.beacon.automatic_enabled || link.reconnect_selected_peer)
        throw std::runtime_error("Fresh station fixture required");
    const auto before = revision, radio_before = radio_revision;
    capture("root.png");
    click("Fixed station setup");
    capture("identity.png");
    click("Edit symbol");
    click("Police");
    click("Save & continue");
    required("1/4 Identity");
    required("Police");
    click("Next");
    click("Next");
    required("Enter both coordinates.");
    number("Latitude (deg)", "91");
    required("Invalid value");
    click("Cancel");
    number("Latitude (deg)", "25.125");
    number("Longitude (deg)", "102.5");
    click("Position ambiguity");
    key(InputKey::Enter);
    capture("privacy.png");
    key(InputKey::Down);
    key(InputKey::Down);
    key(InputKey::Enter);
    click("Save");
    required("~1.85 km");
    capture("position.png");
    click("Next");
    click("Timed interval");
    capture("interval.png");
    auto* input = lv_group_get_focused(lv_group_get_default());
    if (!input || !lv_obj_check_type(input, &lv_textarea_class)) throw std::runtime_error("Expected interval input");
    lv_textarea_set_text(input, "61");
    click("Save");
    required("Interval: 30 s to 1 h");
    lv_group_focus_obj(input);
    key(InputKey::Down);
    auto* units = lv_group_get_focused(lv_group_get_default());
    if (!units || !lv_obj_check_type(units, &lv_dropdown_class)) throw std::runtime_error("Unit picker missing");
    key(InputKey::Enter);
    key(InputKey::Down);
    key(InputKey::Enter);
    if (lv_dropdown_get_selected(units) != 2) throw std::runtime_error("Hour selection failed");
    lv_textarea_set_text(input, "0.5");
    click("Save");
    if (!find(find, root, ::ui::i18n::format("%s min", "30").c_str())) throw std::runtime_error("Half hour did not render as 30 min");
    click("Automatic beacon");
    click("Auto reconnect");
    capture("radio.png");
    click("Review");
    capture("review.png");
    required("RF transmit off");
    key(InputKey::Backspace);
    required("3/4 Beacon & radio");
    press_char(shell, 'm');
    tick();
    if (!lv_obj_is_visible(required("Cancel"))) throw std::runtime_error("Setup menu did not open");
    press_char(shell, 'm');
    tick();
    if (find(find, root, ::ui::i18n::tr("Cancel"))) throw std::runtime_error("Setup menu did not close");
    press_char(shell, 'm');
    tick();
    click("Cancel");
    read();
    if (revision != before || radio_revision != radio_before || saved.symbols[0][1] != '[') throw std::runtime_error("Cancel wrote station settings");
    click("Fixed station setup");
    click("Next");
    number("Latitude (deg)", "25.125");
    number("Longitude (deg)", "102.5");
    click("Position ambiguity");
    auto* box = lv_group_get_focused(lv_group_get_default());
    if (!box || !lv_obj_check_type(box, &lv_dropdown_class)) throw std::runtime_error("Expected ambiguity selector");
    lv_dropdown_set_selected(box, 2);
    click("Save");
    click("Next");
    number("Timed interval", "30");
    click("Automatic beacon");
    click("Auto reconnect");
    click("Review");
    click("Apply settings");
    for (unsigned i = 0; i < 30 && !find(find, root, ::ui::i18n::tr("Station status")); ++i) tick();
    expect_saved();
    if (revision != before + 1 || radio_revision != radio_before + 1) throw std::runtime_error("Unexpected settings revision");
    required("RF transmit off");
    capture("status.png");
    click("Next beacon");
    required("RF transmit");
    key(InputKey::Backspace);
    required("Station status");
    press_char(shell, 'm');
    tick();
    click("Beacon");
    required("RF transmit off");
    click("Send beacon now");
    required("Beacon unavailable: check APRS and RF TX");
    expect_saved();
    std::cout << "Fixed setup, cancellation, privacy, persistence and blocked TX passed\n";
    return true;
}
