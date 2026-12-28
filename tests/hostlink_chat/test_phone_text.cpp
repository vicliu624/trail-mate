#include "app/app_facade_access.h"
#include "platform/shared/ble/phone_text.h"
#include <cassert>

namespace
{
struct App : fake_app::MessagingFacade
{
    fake_app::Config config;
    const auto& readConfig() const { return config; }
};
} // namespace

int main()
{
    using namespace chat;
    App app;
    auto& service = app.getChatService();
    auto& contacts = app.getContactService();
    MessageId receipt = 0;
    const auto submit = [&](const phone::PhoneTextTarget& target)
    {
        receipt = UINT32_MAX;
        const bool sent = platform::shared::ble_bridge::submitPhoneText(app, target, "hello", 23, receipt);
        assert(receipt == (sent ? 23U : 0U));
        return sent;
    };
    constexpr auto mt = MeshProtocol::Meshtastic;
    constexpr auto mc = MeshProtocol::MeshCore;
    constexpr auto primary = ChannelId::PRIMARY;
    assert(submit({mt, primary, UINT32_MAX}) && service.message.peer == 0);
    assert(submit({mt, primary, 77}) && service.message.peer == 77);
    contacts.ignored = true;
    assert(!submit({mt, primary, 77}));
    contacts.ignored = false;
    app.config.primary_enabled = false;
    assert(!submit({mt, primary, UINT32_MAX}));
    assert(!submit({mt, ChannelId::SECONDARY, 0}));
    assert(!submit({mc, primary, 0}));

    app.config.mesh_protocol = mc;
    app.config.meshcore_config.meshCoreChannel(0).enabled = true;
    auto& seventh = app.config.meshcore_config.meshCoreChannel(7);
    seventh.enabled = true;
    seventh.key[0] = 1;
    assert(!submit({mt, primary, 77}));
    assert(submit({mc, static_cast<ChannelId>(7), 0}));
    contacts.row.protocol = contacts::NodeProtocolType::MeshCore;
    contacts.row.channel = 0;
    contacts.row.node_id = 77;
    contacts.row.meshcore_public_key[0] = 77;
    contacts.row.meshcore_public_key[5] = 4;
    uint8_t prefix[6]{77, 0, 0, 0, 0, 4};
    const phone::PhoneTextTarget direct{mc, primary, 77, prefix, sizeof(prefix)};
    assert(submit(direct));
    prefix[5] = 5;
    assert(!submit(direct));
    prefix[5] = 4;
    contacts.unique = false;
    assert(!submit(direct));
    contacts.unique = true;
    service.broadcast_only = true;
    assert(!submit(direct));
    assert(!submit({mc, static_cast<ChannelId>(7), 0}));
    assert(submit({mc, primary, 0}));
    service.ready = false;
    assert(!submit({mc, primary, 0}));
    assert(service.sends == 5);
}
