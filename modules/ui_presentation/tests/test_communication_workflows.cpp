#include "communication/discovery.h"
#include "ui/presentation_sources/communication_overlays.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include "ui_presentation/contacts/directory.h"
#include "ui_presentation/position/position_policy.h"

#include <array>
#include <cassert>
#include <cstring>

namespace
{
using namespace ui::chat;
using communication::business::Disposition;
using communication::business::disposition;
using communication::business::Message;
using ui::UiActionFailure;
using ui::UiActionResult;
constexpr auto extension = static_cast<ChatProtocolKind>(0x80);

ConversationId destination(ChatProtocolKind protocol)
{
    ConversationId target;
    target.kind = protocol == ChatProtocolKind::TrailMate ? ConversationKind::Team : ConversationKind::DirectPeer;
    target.primary = 42;
    target.secondary = 7;
    target.protocol = protocol;
    if (protocol == ChatProtocolKind::Aprs)
    {
        target.primary = target.secondary = 0;
        target.aprs.local = {{'N', '0', 'T', 'E', 'S', 'T'}, 7};
        target.aprs.peer = {{'N', '0', 'C', 'A', 'L', 'L'}, 0};
    }
    if (protocol == ChatProtocolKind::Reticulum)
    {
        target.has_reticulum_destination_hash = true;
        target.reticulum_destination_hash[15] = 1;
    }
    return target;
}

struct Endpoint final : IChatActionSink, IChatPresentationSource, IConversationUpdates
{
    ConversationId target{};
    Submission ticket{};
    unsigned sent = 0;
    unsigned reads = 0;
    bool available = true;
    bool overflow = false;
    bool wrong_scope = false;
    size_t channel_count = 1;
    MessageKind content = MessageKind::Text;
    communication::business::PeerKey expected{};

    bool bindRecipient(const ConversationId& id, const communication::business::PeerKey& key) override
    {
        return available && id == target && key == expected;
    }

    UiActionResult selectConversation(ConversationId id) override
    {
        return available && target == id ? UiActionResult::success() : UiActionResult::fail(UiActionFailure::NotReady);
    }

    UiActionResult sendMessage(const SendMessageView& body) override
    {
        if (body.conversation != target || !available) return UiActionResult::fail(UiActionFailure::Rejected);
        ++sent;
        ticket = {sent, target};
        return UiActionResult::success();
    }

    UiActionResult markReadThrough(ConversationId id, const MessageRef& row, uint64_t& token) override
    {
        token = 0;
        if (id != target || row.local_id != 81) return UiActionResult::fail(UiActionFailure::InvalidInput);
        ++reads;
        return UiActionResult::success();
    }

    UiActionResult submit(const SendMessageView& body, Submission& accepted) override
    {
        auto result = sendMessage(body);
        accepted = result.ok ? ticket : Submission{};
        return result;
    }
    bool poll(uint64_t, SubmissionResult&, uint64_t&) override { return false; }

    bool buildChatWorkspaceSnapshot(const ChatWorkspaceRequest& request, ChatWorkspaceSnapshot& out) const override
    {
        resetChatWorkspaceSnapshot(out);
        if (!available) return false;
        out.header.valid = true;
        out.conversation_count = 1;
        out.conversations[0].id = target;
        out.conversations[0].unread_count = reads ? 0 : 1;
        if (!request.selected.isValid())
        {
            out.conversation_count = 0;
            for (size_t i = request.conversation_offset; i < channel_count && out.conversation_count < 16; ++i)
            {
                auto& row = out.conversations[out.conversation_count++];
                row.id = target;
                row.id.primary += i;
            }
            return true;
        }
        out.selected_conversation = target;
        out.message_count = overflow ? out.kMaxMessages + 1 : 1;
        auto& row = out.messages[0];
        row.conversation = target;
        if (wrong_scope) ++row.conversation.secondary;
        row.ref.protocol = static_cast<uint8_t>(target.protocol);
        row.ref.kind = content;
        row.ref.protocol_id = 17; // deliberately reused across networks and media
        row.ref.local_id = 81;
        row.sender_node_id = 42;
        out.location_participant_count = 1;
        out.location_participants[0].valid = true;
        return true;
    }
};

ConversationActions writable(const ConversationId& id)
{
    ConversationActions result{};
    result.compose = result.retry = result.share_location = true;
    result.voice = true;
    result.voice_target = {id.primary, static_cast<uint8_t>(id.protocol), static_cast<uint8_t>(id.secondary)};
    result.send_failure = UiActionFailure::None;
    result.max_text_bytes = 5;
    return result;
}

void workflows()
{
    constexpr ChatProtocolKind networks[] = {ChatProtocolKind::Meshtastic, ChatProtocolKind::MeshCore,
                                             ChatProtocolKind::Reticulum, ChatProtocolKind::TrailMate,
                                             ChatProtocolKind::Aprs, extension};
    std::array<Endpoint, std::size(networks)> endpoints{};
    std::array<ConversationProvider, std::size(networks)> providers{};
    for (size_t i = 0; i < providers.size(); ++i)
    {
        auto& endpoint = endpoints[i];
        endpoint.target = destination(networks[i]);
        providers[i] = {networks[i], &endpoint, &endpoint, &endpoint, writable};
    }
    ChatWorkspaceModel model(ConversationBindings{providers.data(), providers.size()});
    ChatWorkspaceSnapshot snapshot;
    const auto missing = destination(static_cast<ChatProtocolKind>(0xe0));
    Message previous;
    for (auto& endpoint : endpoints)
    {
        const auto id = endpoint.target;
        assert(model.selectConversation(id).ok && model.buildSnapshot(snapshot));
        assert(snapshot.selected_conversation == id && snapshot.location_participant_count == 1);
        assert(snapshot.messages[0].sameRecord(snapshot.messages[0]));
        assert(!snapshot.messages[0].sameRecord(previous));
        previous = snapshot.messages[0];
        const auto caps = model.actions(id);
        assert(caps.compose && !caps.retry && !caps.share_location);
        assert(caps.voice == (id.primary != 0));
        if (id.protocol == extension) assert(caps.voice && caps.voice_target.target_id == 42);
        assert(model.sendMessage("123456").failure == UiActionFailure::InvalidInput && !endpoint.sent);
        assert(model.sendMessage("hello").ok && model.pendingSubmission() == 1);
        assert(model.sendMessage("again").failure == UiActionFailure::Busy);
        assert(!model.finishSubmission(missing.protocol, {1, true}));
        assert(!model.finishSubmission(id.protocol, {2, true}));
        assert(!model.selectConversation(missing).ok && model.pendingSubmission() == 1);
        snapshot.selected_conversation = missing;
        assert(!model.markVisibleRead(snapshot).ok && !endpoint.reads);
        model.setMessageOffset(10);
        assert(model.buildConversationPage(extension, 0, snapshot));
        assert(model.messageOffset() == 10 && model.selectedConversation() == id);
        assert(model.finishSubmission(id.protocol, {1, true}));
        assert(model.messageOffset() == 0 && !model.finishSubmission(id.protocol, {1, true}));
        assert(model.buildSnapshot(snapshot) && model.markVisibleRead(snapshot).ok && endpoint.reads == 1);
        assert(model.sendMessage("retry").ok);
        model.cancelPending();
        assert(!model.finishSubmission(id.protocol, {2, true}));
    }

    auto& extra = endpoints.back();
    extra.channel_count = 36;
    size_t visited = 0;
    assert(model.visitConversations(extension, snapshot, [&](const auto& row)
                                    {
        assert(row.id.primary == 42 + visited++);
        return true; }));
    assert(visited == 36 && model.selectedConversation() == extra.target);
    extra.channel_count = 1;
    extra.target.protocol = missing.protocol;
    assert(!model.visitConversations(extension, snapshot, [](const auto&)
                                     { return true; }));
    extra.target.protocol = extension;
    for (auto kind : {MessageKind::Voice, MessageKind::SharedLocation, MessageKind::Waypoint, MessageKind::Command})
    {
        extra.content = kind;
        assert(model.buildSnapshot(snapshot));
        assert(!snapshot.messages[0].sameRecord(previous));
    }
    for (auto kind : {MessageKind::PositionReport, MessageKind::IdentityAnnouncement, MessageKind::Acknowledgement,
                      MessageKind::Telemetry, MessageKind::PositionRequest, MessageKind::Weather, MessageKind::Unsupported})
    {
        extra.content = kind;
        assert(!model.buildSnapshot(snapshot) && !snapshot.header.valid && !snapshot.message_count);
        assert(extra.reads == 1);
    }
    extra.content = MessageKind::Text;
    extra.wrong_scope = true;
    assert(!model.buildSnapshot(snapshot));
    extra.wrong_scope = false;
    extra.overflow = true;
    assert(!model.buildSnapshot(snapshot));
    extra.overflow = false;
    extra.available = false;
    assert(!model.buildSnapshot(snapshot) && !model.sendMessage("hello").ok);
    extra.available = true;
    assert(model.buildSnapshot(snapshot));
    assert(model.sendMessage("hello").ok);
    const auto pending = model.pendingSubmission();
    endpoints[0].available = false;
    assert(!model.selectConversation(endpoints[0].target).ok);
    assert(model.selectedConversation() == extra.target && model.pendingSubmission() == pending);
    endpoints[0].available = true;
    assert(model.selectConversation(endpoints[0].target).ok);
    assert(!model.pendingSubmission() && !model.finishSubmission(extension, {pending, true}));

    const ConversationProvider duplicated[] = {providers[0], providers[0]};
    ChatWorkspaceModel invalid(ConversationBindings{duplicated, 2});
    assert(!invalid.selectConversation(endpoints[0].target).ok);
    assert(!invalid.buildConversationPage(networks[0], 0, snapshot));
    assert(model.buildSnapshot(snapshot) && !invalid.markVisibleRead(snapshot).ok);
}

bool permit_delete = false;
bool active = true;
unsigned read_commits = 0;
unsigned delete_count = 0;
ConversationId inspected;
ConversationMenu toolsFor(const ConversationId& id)
{
    if (id != destination(extension)) return {};
    ConversationMenu menu;
    menu.details = [](const ConversationId& target)
    { inspected = target; return true; };
    if (permit_delete)
        menu.delete_history = [](const ConversationId&)
        { ++delete_count; return true; };
    return menu;
}

void menuWorkflow()
{
    Endpoint extra;
    extra.target = destination(extension);
    const auto target = extra.target;
    const auto other = destination(ChatProtocolKind::MeshCore);
    ConversationProvider provider{extension, &extra, &extra, &extra, writable, toolsFor};
    provider.refresh_ms = 1000;
    provider.current = [](const ConversationId&)
    { return active; };
    provider.read_committed = []
    { ++read_commits; };
    provider.share_marker = [](const ConversationId& selected, uint8_t icon) -> const char*
    { return selected == destination(extension) && icon == 4 ? nullptr : "invalid marker"; };
    provider.retry = [](const ConversationId& selected, const MessageRef& ref) -> const char*
    { return selected == destination(extension) && ref.protocol_id == 17 ? nullptr : "wrong message"; };
    ChatWorkspaceModel model(ConversationBindings{&provider, 1});
    assert(model.supports(target, ConversationCommand::Details));
    assert(model.invoke(target, ConversationCommand::Details).ok && inspected == target);
    assert(!model.supports(target, ConversationCommand::Ping) && !model.invoke(target, ConversationCommand::Ping).ok);
    assert(!model.invoke(other, ConversationCommand::Details).ok);
    assert(!model.selectedConversation().isValid() && !extra.reads);
    permit_delete = true;
    assert(model.supports(target, ConversationCommand::DeleteHistory));
    // Permission changes between opening the confirmation and clicking it.
    permit_delete = false;
    assert(!model.invoke(target, ConversationCommand::DeleteHistory).ok && !delete_count);
    permit_delete = true;
    assert(model.invoke(target, ConversationCommand::DeleteHistory).ok && delete_count == 1);
    assert(model.selectConversation(target).ok && !model.shareMarker(4) && model.shareMarker(7));
    MessageRef ref;
    ref.protocol_id = 17;
    assert(!model.retry(ref));
    ref.kind = MessageKind::Unsupported;
    assert(model.retry(ref));
    ChatWorkspaceSnapshot page;
    assert(model.refreshPeriod() == 1000 && model.buildSnapshot(page));
    assert(model.markVisibleRead(page).ok && read_commits == 1);
    active = false;
    assert(!model.isCurrent(target) && !model.actions(target).compose);
    assert(!model.markVisibleRead(page).ok && read_commits == 1 && extra.reads == 1);
    assert(!model.selectConversation(target).ok && !model.buildSnapshot(page) && !page.header.valid);
    assert(!model.invoke(target, ConversationCommand::DeleteHistory).ok && delete_count == 1);
    assert(model.shareMarker(4) && !model.sendMessage("stale").ok && !extra.sent);
    active = true;
}

void conversationEntry()
{
    using communication::business::PeerKey;
    Endpoint source;
    source.target = destination(extension);
    ConversationProvider provider{extension, &source, &source, &source, writable};
    ChatWorkspaceModel model(ConversationBindings{&provider, 1});
    const uint8_t bytes[] = {9, 7, 1, 2, 3, 4};
    const auto subject = PeerKey::fromBytes(extension, bytes, sizeof(bytes));
    ConversationRequest draft{source.target, ConversationMode::Compose, subject};
    assert(model.open(draft).failure == UiActionFailure::PeerUnresolved);
    assert(!model.selectedConversation().isValid() && !source.reads);
    source.expected = subject;
    ChatWorkspaceModel compact(source, source);
    assert(compact.open({source.target, ConversationMode::History, subject}).ok && !source.reads);
    assert(model.open(draft).ok && model.selectedConversation() == source.target);
    assert(!source.reads && !source.sent && model.actions(source.target).voice);
    assert(model.sendMessage("one").ok);
    const auto ticket = model.pendingSubmission();
    auto stale = draft;
    stale.peer.bytes[5] ^= 1;
    assert(!model.open(stale).ok && model.pendingSubmission() == ticket);
    stale.peer.protocol = ChatProtocolKind::Meshtastic;
    assert(model.open(stale).failure == UiActionFailure::InvalidInput);
    stale = draft;
    stale.peer.size = 0;
    assert(!model.open(stale).ok);
    assert(model.finishSubmission(extension, {ticket, true}));

    // A notification opens the historical address even if sending was
    // revoked. Merely following it must not mark anything read.
    provider.actions = [](const ConversationId&)
    { return ConversationActions{}; };
    assert(!model.open(draft).ok);
    assert(model.open({source.target}).ok && !source.reads);
    ChatWorkspaceSnapshot page;
    assert(model.buildSnapshot(page));
    page.has_newer_messages = true;
    assert(!model.markVisibleRead(page).ok && !source.reads);
    page.has_newer_messages = false;
    assert(model.markVisibleRead(page).ok && source.reads == 1);
    assert(!model.sendMessage("two").ok && source.sent == 1);
    provider.current = [](const ConversationId&)
    { return false; };
    assert(!model.open({source.target}).ok && !model.markVisibleRead(page).ok && source.reads == 1);
}

void directoryWorkflow()
{
    using ui::directory::Section;
    ui::directory::Sections features;
    features.channels = features.groups = features.discover = true;
    assert(features.allows(Section::Groups) && features.allows(Section::Broadcast));
    assert(features.retain(Section::Discover) == Section::Discover && !features.allows(Section::Team));
    // This provider uses its own address scheme for a shared room. Its
    // channel and named groups coexist without any change to the workspace.
    Endpoint source;
    source.target.kind = ConversationKind::Channel;
    source.target.protocol = extension;
    source.target.primary = 47;
    ConversationProvider provider{extension, &source, &source, &source, writable};
    ChatWorkspaceModel model(ConversationBindings{&provider, 1});
    ConversationRequest draft{source.target, ConversationMode::Compose};
    assert(model.open(draft).ok && !source.reads);
    assert(model.sendMessage("hello").ok && source.sent == 1);
    assert(model.finishSubmission(extension, {model.pendingSubmission(), true}));
    features.channels = false;
    provider.actions = [](const ConversationId&)
    { return ConversationActions{}; };
    assert(features.retain(Section::Broadcast) == Section::Contacts);
    assert(features.retain(Section::Groups) == Section::Groups);
    assert(!model.open(draft).ok && !model.sendMessage("again").ok && source.sent == 1);
    assert(model.open({source.target}).ok);
    ChatWorkspaceSnapshot page;
    assert(model.buildSnapshot(page) && model.markVisibleRead(page).ok && source.reads == 1);
}

// Install a whole independent network alongside the normal mesh and team.
// The test consumes the same adapter list, storage and overlays as the shell.
struct TrialPorts
{
    ChatProtocolKind active = ChatProtocolKind::MeshCore;
    Endpoint selected;
    Endpoint roster;
    Endpoint extra;
    ConversationProvider mesh() { return {active, &selected, &selected, &selected, writable}; }
    ConversationProvider team() { return {ChatProtocolKind::TrailMate, &roster, &roster, &roster, writable}; }
};

struct TrialLayer
{
    unsigned& count;
    explicit TrialLayer(unsigned* mounted, void*, int) : count(*mounted) { ++count; }
    ~TrialLayer() { --count; }
};

struct TrialNetwork
{
    using Layer = TrialLayer;
    struct Inbox
    {
        static constexpr auto protocol = extension;
        static constexpr size_t limit(size_t capacity) { return capacity; }
        static int unread(int) { return 1; }
        static size_t recent(ConversationRow* rows, size_t capacity, size_t& available)
        {
            available = 1;
            if (!rows || !capacity) return 0;
            rows[0].id = destination(protocol);
            rows[0].unread_count = 1;
            return 1;
        }
        static bool canOpen(const ConversationId& id) { return id == destination(extension); }
    };

    static auto owner(TrialPorts&) { return extension; }
    static ConversationProvider conversation(TrialPorts& ports)
    {
        auto& source = ports.extra;
        ConversationProvider route{source.target.protocol, &source, &source, &source, writable, toolsFor};
        route.share_marker = [](const ConversationId& id, uint8_t symbol) -> const char*
        { return Inbox::canOpen(id) && symbol == 4 ? nullptr : "invalid marker"; };
        return route;
    }

    static auto discovery()
    {
        using namespace communication::business;
        auto result = DiscoveryCapabilities::passiveOnly();
        result.enable(DiscoveryIntent::ScanNeighbors);
        return result;
    }
};

void productAssembly()
{
    using namespace ui::presentation_sources;
    using namespace communication::business;
    using Plan = product_composition::CommunicationPlan<ActiveMesh, CurrentTeam, TrialNetwork>;
    static_assert(Plan::count == 3);
    static_assert(sizeof(CommunicationOverlays<Plan>) == sizeof(void*));
    TrialPorts ports;
    ports.selected.target = destination(ports.active);
    ports.roster.target = destination(ChatProtocolKind::TrailMate);
    auto& endpoint = ports.extra;
    endpoint.target = destination(extension);
    const auto target = endpoint.target;
    const uint8_t address[] = {1, 2, 3, 4, 5, 6};
    endpoint.expected = PeerKey::fromBytes(extension, address, sizeof(address));
    ConversationProvider routes[Plan::count]{};
    assert(Plan::bind(ports, routes));
    ChatWorkspaceModel workspace(ConversationBindings{routes, Plan::count});
    assert(workspace.providers().valid());
    assert(workspace.provider(target)->source == &endpoint);
    assert(workspace.provider(ports.roster.target)->source == &ports.roster);
    assert(workspace.provider(ports.selected.target)->source == &ports.selected);

    using Pair = product_composition::CommunicationPlan<ActiveMesh, TrialNetwork>;
    int badge = 0;
    ConversationRow preview{};
    Pair::forEachInbox([&](auto source)
                       {
                          badge += source.unread(0);
                          size_t total = 0;
                          assert(source.recent(nullptr, 0, total) == 0 && total == 1);
                          assert(source.recent(&preview, source.limit(1), total) == 1);
                          assert(preview.id.protocol == source.protocol && source.canOpen(preview.id)); });
    assert(preview.id == target && preview.unread_count == badge && badge == 1);
    auto request = ConversationRequest{preview.id, ConversationMode::History, endpoint.expected};
    assert(workspace.open(request).ok && !endpoint.reads);
    ChatWorkspaceSnapshot page;
    assert(workspace.buildSnapshot(page) && workspace.markVisibleRead(page).ok);
    assert(endpoint.reads == 1 && !ports.selected.reads && !ports.roster.reads);
    assert(workspace.invoke(target, ConversationCommand::Details).ok && inspected == target);
    assert(workspace.sendMessage("hello").ok);
    assert(!workspace.finishSubmission(ports.active, {workspace.pendingSubmission(), true}));
    assert(workspace.finishSubmission(extension, {workspace.pendingSubmission(), true}));
    assert(!workspace.shareMarker(4) && workspace.shareMarker(5));
    assert(workspace.actions(target).voice_target.presentation_protocol == static_cast<uint8_t>(extension));
    for (auto kind : {MessageKind::Voice, MessageKind::SharedLocation})
    {
        endpoint.content = kind;
        assert(workspace.buildSnapshot(page) && page.messages[0].ref.kind == kind);
    }
    assert(!ports.selected.sent && !ports.roster.sent);
    endpoint.expected.bytes[5] ^= 1;
    assert(!workspace.open(request).ok);
    auto discovery = TrialNetwork::discovery();
    assert(discovery.transmits(DiscoveryIntent::ScanNeighbors));
    assert(!discovery.transmits(DiscoveryIntent::Passive));
    constexpr ui::directory::Sections both{true, true, true, true, true, true};
    constexpr auto sections = Plan::Network::directory(both, false, true);
    static_assert(sections.groups && sections.channels && !sections.team && sections.discover);
    unsigned mounted = 0;
    CommunicationOverlays<Plan> overlays;
    overlays.mount(&mounted, nullptr, 0);
    assert(mounted == 1);
    overlays.reset();
    assert(!mounted);
    // A wrong owner and a duplicate registration both fail atomically.
    endpoint.target.protocol = ChatProtocolKind::Meshtastic;
    assert(!Plan::bind(ports, routes));
    for (const auto& route : routes) assert(!route.source);
    endpoint.target = target;
    ports.active = ChatProtocolKind::Mixed;
    assert(!Plan::bind(ports, routes));
    ports.active = extension;
    assert(!Plan::bind(ports, routes));
    for (const auto& route : routes) assert(!route.sink);
}

void atomicSemantics()
{
    static_assert(disposition(MessageKind::PositionRequest) == Disposition::Request);
    static_assert(disposition(MessageKind::Acknowledgement) == Disposition::Evidence);
    static_assert(disposition(MessageKind::PositionReport) == Disposition::Observation);
    static_assert(disposition(MessageKind::SharedLocation) == Disposition::Conversation);
    static_assert(sizeof(Message) <= 80 && sizeof(MessageRef) <= 32);
    using namespace ui::position;
    assert(evaluate(Basis::Designated, Purpose::ShareTarget, 0, 0, true) == Decision::Available);
    assert(evaluate(Basis::Designated, Purpose::Participant, 0, 0, true) == Decision::WrongBasis);
    assert(evaluate(Basis::Report, Purpose::Map, 0, 0, true, true) == Decision::Stale);
    assert(evaluate(Basis::Report, Purpose::History, 0, 0, true, true, false) == Decision::Restricted);
    Message first;
    first.conversation = destination(ChatProtocolKind::Reticulum);
    first.ref.protocol_id = 1;
    auto other = first;
    ++other.conversation.reticulum_destination_hash[15];
    assert(!first.sameRecord(other));
    other = first;
    ++other.sender_node_id;
    assert(!first.sameRecord(other));
    other = first;
    other.outgoing = true;
    assert(!first.sameRecord(other));
    other = first;
    other.ref.kind = MessageKind::Voice;
    assert(!first.sameRecord(other));
}
} // namespace

int main()
{
    workflows();
    menuWorkflow();
    conversationEntry();
    directoryWorkflow();
    atomicSemantics();
    productAssembly();
}
