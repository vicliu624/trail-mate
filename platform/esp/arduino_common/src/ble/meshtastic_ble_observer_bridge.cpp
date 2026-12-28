#include "ble/meshtastic_ble_observer_bridge.h"

#include "ble/meshtastic_ble.h"

namespace ble
{

MeshtasticBleObserverBridge::MeshtasticBleObserverBridge(app::IAppBleFacade& app, MeshtasticBleService& service)
    : app_(app), service_(service)
{
}

MeshtasticBleObserverBridge::~MeshtasticBleObserverBridge()
{
    unregisterObservers();
}

void MeshtasticBleObserverBridge::registerObservers()
{
    if (registered_)
    {
        return;
    }

    app_.getChatService().addIncomingMessageObserver(this);
    app_.getChatService().addOutgoingTextObserver(this);
    if (auto* team = app_.getTeamService())
    {
        team->addIncomingDataObserver(this);
    }
    registered_ = true;
}

void MeshtasticBleObserverBridge::unregisterObservers()
{
    if (!registered_)
    {
        return;
    }

    app_.getChatService().removeIncomingMessageObserver(this);
    app_.getChatService().removeOutgoingTextObserver(this);
    if (auto* team = app_.getTeamService())
    {
        team->removeIncomingDataObserver(this);
    }
    registered_ = false;
}

void MeshtasticBleObserverBridge::onCommittedMessage(const chat::ChatMessage& owner, const chat::MeshIncomingText& msg)
{
    if (owner.protocol != chat::MeshProtocol::Meshtastic)
    {
        return;
    }
    service_.handleIncomingTextFromApp(msg);
}

void MeshtasticBleObserverBridge::onOutgoingText(const chat::MeshIncomingText& msg)
{
    service_.handleOutgoingTextFromApp(msg);
}

void MeshtasticBleObserverBridge::onIncomingData(const chat::MeshIncomingData& msg)
{
    service_.handleIncomingDataFromApp(msg);
}

} // namespace ble
