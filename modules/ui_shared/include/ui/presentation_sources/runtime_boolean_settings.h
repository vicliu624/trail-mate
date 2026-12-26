#pragma once

#include "ui_presentation/common/ui_action_result.h"
#include "ui_presentation/settings/settings_snapshot.h"

namespace app
{
class IAppConfigFacade;
}

namespace ui::presentation_sources
{
ui::UiActionResult applyBooleanSetting(app::IAppConfigFacade& facade,
                                       const ui::settings::SettingsPatchView& patch);
} // namespace ui::presentation_sources
