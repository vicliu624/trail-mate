#pragma once

// Native capture checks only; this file is not part of the application targets.
bool aprsEditorInteractionCheck(ShellSession& shell, CanvasLvglHost& host, const std::string& action)
{
    const bool decimal = action.find("aprs-editor-decimal-") == 0;
    const bool path = action.find("aprs-editor-path-") == 0;
    if (!decimal && !path) return false;
    if (!std::getenv("TRAIL_MATE_SETTINGS_ROOT")) throw std::runtime_error("Private editor store required");
    const bool cancel = action.ends_with("-cancel");
    const bool invalid = action.ends_with("-invalid");
    const bool reload = action.ends_with("-reload");
    if (!cancel && !invalid && !reload && !action.ends_with("-save")) throw std::runtime_error("Unknown editor check");
    auto* service = ::platform::ui::aprs::service();
    ::aprs::Settings settings;
    std::uint64_t revision = 0;
    if (!service || service->settings(settings, revision) != radio_link::Error::None || settings.radio_tx_permitted)
        throw std::runtime_error("Editor check requires RF TX disabled");
    if (!reload)
    {
        settings.position.manual.configured = true;
        settings.position.manual.latitude = 12.5;
        settings.beacon.path.count = 1;
        settings.beacon.path.via[0] = {};
        settings.beacon.path.via[0].callsign.size = 5;
        std::copy_n("WIDE1", 5, settings.beacon.path.via[0].callsign.bytes.data());
        settings.beacon.path.via[0].ssid = 1;
        const auto before_seed = revision;
        if (service->requestSettingsReplace(90, revision, settings).admission != radio_link::Admission::Accepted)
            throw std::runtime_error("Editor seed rejected");
        bool seeded = false;
        for (unsigned i = 0; i < 100 && !seeded; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            seeded = service->settings(settings, revision) == radio_link::Error::None && revision > before_seed;
        }
        if (!seeded) throw std::runtime_error("Editor seed did not commit");
    }
    const auto before = revision;
    if (!::ui::aprs_runtime::openSettings(lv_screen_active())) throw std::runtime_error("Cannot open APRS settings");
    auto* root = lv_obj_get_child(lv_screen_active(), -1);
    auto find = [](auto&& self, lv_obj_t* object, const char* text) -> lv_obj_t*
    {
        if (lv_obj_check_type(object, &lv_label_class) && std::strcmp(lv_label_get_text(object), text) == 0) return object;
        for (std::uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
            if (auto* result = self(self, lv_obj_get_child(object, i), text)) return result;
        return nullptr;
    };
    const auto click = [&](const char* english)
    {
        tick_for(shell, host, std::chrono::milliseconds(200));
        auto* label = find(find, root, ::ui::i18n::tr(english));
        if (!label) throw std::runtime_error(std::string("Editor navigation missing: ") + english);
        lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
    };
    click(decimal ? "Position" : "Beacon");
    click(decimal ? "Manual position" : "RF path");
    tick_for(shell, host, std::chrono::milliseconds(200));
    const char* field = decimal ? "Latitude (deg)" : "Hop 1 call-SSID";
    const auto saved_matches = [&]
    {
        const auto& hop = settings.beacon.path.via[0];
        return decimal ? settings.position.manual.configured && settings.position.manual.latitude == -33.125
                       : settings.beacon.path.count == 1 && hop.callsign.size == 5 &&
                             std::memcmp(hop.callsign.bytes.data(), "WIDE2", 5) == 0 && hop.ssid == 2;
    };
    if (reload)
    {
        if (!saved_matches())
            throw std::runtime_error("Editor persisted value did not survive restart");
        if (!find(find, root, decimal ? "-33.125000" : "WIDE2-2"))
            throw std::runtime_error("Editor reloaded value was not displayed");
        std::cout << "Native editor restart readback passed: " << action << '\n';
        return true;
    }
    click(field);
    tick_for(shell, host, std::chrono::milliseconds(200));
    auto* input = lv_group_get_focused(lv_group_get_default());
    if (!lv_obj_check_type(input, &lv_textarea_class)) throw std::runtime_error("Editor textarea missing");
    lv_textarea_set_cursor_pos(input, LV_TEXTAREA_CURSOR_LAST);
    const auto length = std::strlen(lv_textarea_get_text(input));
    for (std::size_t i = 0; i < length; ++i)
    {
        press(shell, InputKey::Backspace);
        tick_for(shell, host, std::chrono::milliseconds(40));
    }
    if (lv_textarea_get_text(input)[0]) throw std::runtime_error("Editor keyboard erase failed");
    const char* value = decimal ? (invalid ? "91" : "-33.125") : (invalid ? "WIDE2-16" : "WIDE2-2");
    for (const char* at = value; *at; ++at)
    {
        press_char(shell, *at);
        tick_for(shell, host, std::chrono::milliseconds(40));
    }
    if (std::strcmp(lv_textarea_get_text(input), value) != 0) throw std::runtime_error("Editor keyboard text mismatch");
    press(shell, InputKey::Down);
    tick_for(shell, host, std::chrono::milliseconds(100));
    if (cancel)
    {
        press(shell, InputKey::Down);
        tick_for(shell, host, std::chrono::milliseconds(100));
    }
    auto* action_label = find(find, root, ::ui::i18n::tr(cancel ? "Cancel" : "Save"));
    if (!action_label || lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(action_label))
        throw std::runtime_error("Editor Save/Cancel not keyboard reachable");
    press(shell, InputKey::Enter);
    tick_for(shell, host, std::chrono::milliseconds(500));
    if (cancel || invalid)
    {
        const auto& hop = settings.beacon.path.via[0];
        if (service->settings(settings, revision) != radio_link::Error::None || revision != before ||
            settings.position.manual.latitude != 12.5 || hop.callsign.size != 5 ||
            std::memcmp(hop.callsign.bytes.data(), "WIDE1", 5) != 0 || hop.ssid != 1)
            throw std::runtime_error("Editor cancel/rejection changed stored values");
        const auto error = decimal ? ::ui::i18n::format("Invalid %s", ::ui::i18n::tr(field))
                                   : std::string(::ui::i18n::tr("Invalid value"));
        if (invalid && (!lv_obj_is_valid(input) || !find(find, root, error.c_str())))
            throw std::runtime_error("Invalid editor value did not retain localized correction feedback");
    }
    else
    {
        bool committed = false;
        for (unsigned i = 0; i < 100 && !committed; ++i)
        {
            tick_for(shell, host, std::chrono::milliseconds(50));
            committed = service->settings(settings, revision) == radio_link::Error::None && revision > before && saved_matches();
        }
        if (!committed) throw std::runtime_error("Editor valid value did not persist");
        tick_for(shell, host, std::chrono::milliseconds(200));
        if (!find(find, root, ::ui::i18n::tr("Saved"))) throw std::runtime_error("Saved feedback missing");
    }
    if (!invalid)
    {
        auto* label = find(find, root, ::ui::i18n::tr(field));
        if (!label || find(find, root, ::ui::i18n::tr("Cancel")) ||
            lv_group_get_focused(lv_group_get_default()) != lv_obj_get_parent(label))
            throw std::runtime_error("Editor did not restore field focus");
    }
    if (settings.radio_tx_permitted) throw std::runtime_error("Editor check enabled RF TX");
    std::cout << "Native decimal/path editor passed: " << action << " revision=" << revision << '\n';
    return true;
}
