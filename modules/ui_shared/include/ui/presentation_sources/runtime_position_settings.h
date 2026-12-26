#pragma once

#include "ui_presentation/common/ui_action_result.h"
#include "ui_presentation/settings/settings_snapshot.h"

namespace app
{
class IAppConfigFacade;
}

namespace ui::presentation_sources
{

// Applies GPS/map values synchronously without copying the application config.
// Unsupported means that the caller should try a different settings owner.
ui::UiActionResult applyPositionSetting(app::IAppConfigFacade& facade,
                                        const ui::settings::SettingsPatchView& patch);

} // namespace ui::presentation_sources
