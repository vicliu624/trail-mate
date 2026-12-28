#include "ui/screens/chat/chat_protocol_support.h"

#include "app/app_config.h"
#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_traits.h"
#include "chat/ports/i_mesh_adapter.h"

namespace chat::ui::support
{

chat::MeshProtocol active_mesh_protocol()
{
    return app::configFacade().readConfig().mesh_protocol;
}

bool supports_team_chat()
{
    const auto* adapter = app::messagingFacade().getMeshAdapter();
    return adapter && chat::infra::canonicalMeshProtocol(adapter->backendProtocol()) == chat::infra::canonicalMeshProtocol(active_mesh_protocol()) &&
           adapter->getCapabilities().supports_unicast_appdata;
}

} // namespace chat::ui::support
