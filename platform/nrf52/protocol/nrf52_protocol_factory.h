#pragma once

#include "chat/domain/chat_types.h"
#include "platform/nrf52/arduino_common/settings_file_store.h"

namespace chat
{
class MeshAdapterRouterCore;
namespace contacts
{
class ContactService;
}
namespace runtime
{
class SelfIdentityProvider;
}
} // namespace chat

namespace platform::nrf52::protocol
{

// The shared settings schema has a different factory default. Only a
// confirmed new installation selects the board's default radio implicitly.
constexpr chat::MeshProtocol startupProtocol(arduino_common::settings_file::StoreStatus status,
                                             chat::MeshProtocol stored)
{
    using Status = arduino_common::settings_file::StoreStatus;
    if (status == Status::NotFound) return chat::MeshProtocol::Meshtastic;
    return status == Status::Ok ? stored : static_cast<chat::MeshProtocol>(0);
}

bool supportsProtocol(chat::MeshProtocol protocol);
bool selectProtocol(chat::MeshAdapterRouterCore& router, chat::MeshProtocol selected,
                    const chat::runtime::SelfIdentityProvider* identity_provider,
                    chat::contacts::ContactService* contact_service);

} // namespace platform::nrf52::protocol
