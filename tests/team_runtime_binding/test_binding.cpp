#include "ui/chat_ui_runtime.h"
#include <cassert>

struct lv_obj_t;
namespace team::ui::shell
{
struct Host;
}
struct Service
{
    int resets = 0;
    void resetUiState() { ++resets; }
} service;
struct TeamPageKeyStorePortAdapter
{
};
struct TeamPageControllerPortAdapter
{
    Service* value;
    explicit TeamPageControllerPortAdapter(Service* ptr) : value(ptr) {}
};
using TeamPagePairingPortAdapter = TeamPageControllerPortAdapter;
struct TeamPageRuntimePort
{
    bool controller, pairing;
    TeamPageRuntimePort(TeamPageControllerPortAdapter* c, TeamPagePairingPortAdapter* p, TeamPageKeyStorePortAdapter* store)
        : controller(c), pairing(p)
    {
        assert(store && (!c || c->value) && (!p || p->value));
    }
};
struct Chat final : chat::ui::IChatUiRuntime
{
    chat::ui::ChatUiState state = chat::ui::ChatUiState::ChannelList;
    bool active = false;
    void update() override {}
    void onChatEvent(sys::Event*) override {}
    chat::ui::ChatUiState getState() const override { return state; }
    bool isTeamConversationActive() const override { return active; }
} conversation;

namespace app
{
static bool bound = false;
struct Services
{
    int mask = 0;
    Service* getTeamController() { return mask & 1 ? &service : nullptr; }
    Service* getTeamPairing() { return mask & 2 ? &service : nullptr; }
    Chat* getChatUiRuntime() { return mask & 4 ? &conversation : nullptr; }
} services;
bool hasAppFacade() { return bound; }
Services& teamFacade()
{
    assert(bound);
    return services;
}
Services& runtimeFacade() { return teamFacade(); }
} // namespace app
static int opens, closes;
void team_page_create(lv_obj_t*) { ++opens; }
void team_page_destroy() { ++closes; }
bool team_page_handle_event(sys::Event*) { return true; }

#include "binding.inc"

int main()
{
    namespace runtime = team::ui::runtime;
    runtime::enter(nullptr, nullptr);
    assert(!opens);
    for (int i = 0; i < 100; ++i)
    {
        app::bound = true;
        app::services.mask = i % 8;
        runtime::enter(nullptr, nullptr);
        auto port = current_runtime_port();
        assert(port.controller == bool(i & 1) && port.pairing == bool(i & 2));
        conversation.active = true;
        conversation.state = chat::ui::ChatUiState::ChannelList;
        assert(!runtime::is_team_chat_visible());
        conversation.state = chat::ui::ChatUiState::Compose;
        // A draft has a recipient, but no visible timeline to acknowledge.
        assert(!runtime::is_team_chat_visible());
        conversation.state = chat::ui::ChatUiState::Conversation;
        assert(runtime::is_team_chat_visible() == bool(i & 4));
        conversation.active = false;
        assert(!runtime::is_team_chat_visible());
        app::bound = (i % 3 != 0);
        const int expected = service.resets + (app::bound && port.controller);
        runtime::exit(nullptr);
        assert(service.resets == expected && opens == i + 1 && closes == opens);
    }
}
