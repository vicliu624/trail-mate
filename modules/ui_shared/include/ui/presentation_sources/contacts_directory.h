#pragma once

#include "chat/infra/mesh_protocol_traits.h"
#include "ui/presentation_sources/communication_product.h"
#include "ui_presentation/contacts/directory.h"

namespace ui::presentation_sources
{
// Bind the active directory to the existing product features. The shell
// only consumes section availability and keeps independent station cards.
inline directory::Sections directorySections(::chat::MeshProtocol protocol,
                                             bool readable_team, bool local_discovery)
{
    const auto* traits = ::chat::infra::protocolTraits(protocol);
    if (!traits) return {};
    return ProductCommunication::Network::directory(traits->directory, readable_team, local_discovery);
}
} // namespace ui::presentation_sources
