#pragma once

#include "chat/domain/chat_types.h"

namespace chat::ui::support
{

chat::MeshProtocol active_mesh_protocol();
bool supports_team_chat();

} // namespace chat::ui::support
