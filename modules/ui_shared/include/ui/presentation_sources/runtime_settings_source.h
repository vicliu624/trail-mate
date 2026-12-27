#pragma once

#include "ui_presentation/settings/settings_action_sink.h"
#include "ui_presentation/settings/settings_source.h"
#include <cstdint>

namespace settings::ui
{
enum class SettingId : std::uint16_t;
struct SettingsData;
} // namespace settings::ui

namespace ui::presentation_sources
{

class RuntimeSettingsSource final : public ui::settings::ISettingsSource
{
  public:
    void readTcpEndpoint(::settings::ui::SettingsData& fields) const;
    bool buildSettingsSnapshot(ui::settings::SettingsSnapshot& out) const override;
};

class RuntimeSettingsActionSink final : public ui::settings::ISettingsActionSink
{
  public:
    ui::UiActionResult applySetting(
        const ui::settings::SettingsPatchView& patch) override;
    ui::UiActionResult applyTcpEndpoint(::settings::ui::SettingId id, ::settings::ui::SettingsData& fields);
    ui::UiActionResult resetMesh(::settings::ui::SettingsData& fields);
    ui::UiActionResult applyChannelText(::settings::ui::SettingId id, const char* text,
                                        ::settings::ui::SettingsData& fields);
    ui::UiActionResult applyChannelAction(::settings::ui::SettingId id,
                                          ::settings::ui::SettingsData& fields);
};

RuntimeSettingsSource& runtime_settings_source();
RuntimeSettingsActionSink& runtime_settings_action_sink();

} // namespace ui::presentation_sources
