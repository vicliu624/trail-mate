#include "../../modules/core_communication/include/communication/conversation.h"
#include <cassert>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>

namespace chat
{
struct ChatService
{
};
struct IMeshAdapter
{
};
namespace contacts
{
struct ContactService
{
};
} // namespace contacts
} // namespace chat
namespace team
{
struct TeamController
{
};
namespace ui
{
int team_ui_snapshot_store() { return 1; }
int team_ui_chat_log_store() { return 2; }
} // namespace ui
} // namespace team

namespace app
{
struct Services
{
    ::chat::ChatService service;
    ::chat::contacts::ContactService contacts;
    ::chat::IMeshAdapter* mesh = nullptr;
    ::team::TeamController* team = nullptr;
    auto& getChatService() { return service; }
    auto& getContactService() { return contacts; }
    auto* getMeshAdapter() { return mesh; }
    auto* getTeamController() { return team; }
};
Services* services;
bool hasAppFacade() { return services != nullptr; }
Services& messagingFacade() { return *services; }
Services& teamFacade() { return *services; }
} // namespace app

namespace ui::team_actions
{
struct TeamControllerChatCommandPort
{
    ::team::TeamController& controller;
    explicit TeamControllerChatCommandPort(::team::TeamController& value) : controller(value) {}
};
} // namespace ui::team_actions
namespace ui::presentation_sources
{
std::uint32_t selfNodeId() { return 42; }
struct ChatPresentationSource
{
    ::chat::ChatService& service;
    ::chat::contacts::ContactService* contacts;
    void* delivery;
    std::uint32_t (*self_node)();
};
struct RuntimeChatActionSink
{
    ::chat::ChatService& service;
    ::chat::contacts::ContactService* contacts;
};
struct TeamChatPresentationSource
{
    TeamChatPresentationSource(int, int) {}
};
struct TeamChatActionSink
{
    ui::team_actions::TeamControllerChatCommandPort* port;
    TeamChatActionSink(int, int, decltype(port) value) : port(value) {}
};
} // namespace ui::presentation_sources
namespace ui::chat
{
using ::communication::business::ConversationMode;
using ::communication::business::ConversationRequest;
struct ChatWorkspaceModel
{
    struct Result
    {
        bool ok;
    };
    ConversationRequest opened{};
    bool accept = true;
    Result open(const ConversationRequest& request)
    {
        opened = request;
        return {accept};
    }
    static inline int live, created;
    template <class S, class A>
    ChatWorkspaceModel(S&, A&)
    {
        ++live;
        ++created;
    }
    ~ChatWorkspaceModel() { --live; }
};
} // namespace ui::chat
static bool deny;
void* operator new(std::size_t n, const std::nothrow_t&) noexcept
{
    if (deny) return nullptr;
    return ::operator new(n);
}
#include "mono_bindings.inc"

int main()
{
    using Model = ui::chat::ChatWorkspaceModel;
    ChatRuntime direct;
    TeamChatRuntime group;
    app::Services a, b;
    chat::IMeshAdapter adapter;
    team::TeamController controller;
    for (int i = 0; i < 100; ++i)
    {
        app::services = &a;
        a.mesh = nullptr;
        a.team = nullptr;
        deny = true;
        assert(!direct.ensure() && !group.ensure() && !Model::live);
        deny = false;
        assert(direct.ensure() && group.ensure() && !group.binding->sink.port);
        const auto created = Model::created;
        assert(direct.ensure() && group.ensure() && created == Model::created);
        a.mesh = &adapter;
        a.team = &controller;
        assert(direct.ensure() && group.ensure());
        assert(direct.binding->adapter == &adapter);
        assert(direct.binding->source.self_node() == 42);
        assert(direct.binding->sink.contacts == &a.contacts);
        using namespace communication::business;
        ConversationRequest request{};
        request.id.kind = ConversationKind::DirectPeer;
        request.id.protocol = request.peer.protocol = ChatProtocolKind::MeshCore;
        request.id.primary = 42;
        request.id.secondary = 7;
        request.peer.size = 32;
        request.peer.bytes.back() = 1;
        assert(direct.queue(request));
        request.peer.bytes.back() = 2;
        assert(direct.openPending() && !direct.openPending());
        assert(direct.binding->model.opened.peer.bytes.back() == 1);
        assert(direct.binding->model.opened.id.secondary == 7);
        direct.binding->model.accept = false;
        assert(direct.queue(request) && !direct.openPending());
        assert(!direct.pending.isValid() && !direct.openPending());
        request.peer.protocol = ChatProtocolKind::Meshtastic;
        assert(!direct.queue(request));
        request.peer.protocol = ChatProtocolKind::MeshCore;
        request.mode = ConversationMode::Compose;
        assert(!direct.queue(request));
        assert(&group.binding->sink.port->controller == &controller);
        assert(Model::live == 2 && Model::created == created + 2);
        app::services = &b;
        assert(direct.ensure() && &direct.binding->sink.service == &b.service);
        assert(direct.binding->sink.contacts == &b.contacts);
        assert(group.ensure() && !group.binding->sink.port);
        app::services = nullptr;
        assert(!direct.ensure() && !group.ensure() && !Model::live);
    }
}
