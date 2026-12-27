#pragma once

#include "app/app_facade_access.h"
#include "platform/ui/settings_store.h"
#include "ui/screens/settings/settings_data.h"

namespace ui::presentation_sources
{
// Borrow the admin port for one command. Neither the page nor the settings
// model retains a reference across application teardown.
class RuntimeSettingsAdmin
{
  public:
    explicit RuntimeSettingsAdmin(app::IAppAdminFacade& admin = app::appFacade()) : admin_(admin) {}

    void resetNodes() const
    {
        admin_.clearNodeDb();
        for (const char* ns : {"chat_pki", "mc_peers", "lxmf_peers"})
            ::platform::ui::settings_store::clear_namespace(ns);
    }

    void clearMessages() const { admin_.clearMessageDb(); }

    void publishIdentity(::settings::ui::SettingsData& fields) const
    {
        app::configFacade().getEffectiveUserInfo(fields.user_name, sizeof(fields.user_name),
                                                 fields.short_name, sizeof(fields.short_name));
        admin_.broadcastNodeInfo();
    }

  private:
    app::IAppAdminFacade& admin_;
};
} // namespace ui::presentation_sources
