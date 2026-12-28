#include "native_chat.cpp"
#include "sys/clock.h"
#include <cassert>
#include <iterator>

// Inspect the actual keypad binding even when LVGL's auto-add group is unset.
static lv_obj_t* chat_keypad_focus()
{
    for (auto* device = lv_indev_get_next(nullptr); device; device = lv_indev_get_next(device))
    {
        if (lv_indev_get_type(device) != LV_INDEV_TYPE_KEYPAD) continue;
        auto* group = lv_indev_get_group(device);
        if (group) return lv_group_get_focused(group);
    }
    return nullptr;
}

int chat_inbox_focus()
{
    if (!message_list) return -1;
    const auto* focused = chat_keypad_focus();
    if (!focused) return -1;
    for (size_t i = 0; i < message_list->getItemCount(); ++i)
    {
        if (message_list->getItemButton(i) != focused) continue;
        assert(lv_obj_is_visible(focused));
        return static_cast<int>(i);
    }
    return -1;
}

int chat_scroll_y()
{
    if (!conversation || chat_keypad_focus() != conversation->getMsgList()) return -1;
    return lv_obj_get_scroll_y(conversation->getMsgList());
}

// Populate the real page after native_open_page(5/6). All subsequent focus,
// scrolling, action menus and navigation belong to the production controls.
void inbox_test_data(int change)
{
    assert(message_list);
    static constexpr struct
    {
        const char* name;
        const char* text;
        int unread;
    } contacts[] = {
        {"Alex", "Meet at the ridge shelter?", 2},
        {"Maya", "South pass is open", 0},
        {"Theo", "At the blue trail marker", 12},
        {"Nina", "I have the spare radio", 0},
        {"Kai", "On my way", 1},
        {"Riley", "Weather report at 10:15", 0},
        {"Sam", "At the water stop", 3},
        {"Jordan", "Route saved", 0},
        {"Robin", "Arrived at camp", 0},
    };
    std::vector<chat::ConversationMeta> rows(std::size(contacts));
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i].id = chat::ConversationId(chat::ChannelId::PRIMARY, 0x12345678u + i);
        rows[i].name = contacts[i].name;
        rows[i].preview = contacts[i].text;
        rows[i].unread = contacts[i].unread;
        rows[i].last_timestamp = 1789110000 - i * 60;
        if (change == 1 && i == 5) rows[i].unread = 17;
        if (change == 2) rows[i].unread = 0;
    }
    message_list->setConversations(rows);
    if (change == 0) assert(message_list->getItemCount() == rows.size());
    lv_obj_update_layout(message_list->getObj());
}

void inbox_check(int expected, unsigned peer)
{
    assert(message_list && int(message_list->getItemCount()) == expected);
    const auto selected = message_list->getSelectedConversation();
    assert(chat_inbox_focus() >= 0 && selected.kind == ui::chat::ConversationKind::DirectPeer &&
           selected.protocol == ui::chat::ChatProtocolKind::Meshtastic &&
           selected.primary == 0x12345678u + peer && selected.secondary == 0);
}

lv_obj_t* inbox_pointer();

// Exercise the signed controls after capture, without changing any reference
// images. The first page is full and the three other unread owners share
// the same numeric display ID as its first row.
void inbox_page_check(int mode, void (*key)(int))
{
    using ui::chat::ChatProtocolKind;
    constexpr uint32_t peer = 0x12345678u;
    std::vector<chat::ConversationMeta> rows(34);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i].id = chat::ConversationId(chat::ChannelId::PRIMARY, peer + i);
        rows[i].name = "Field";
        rows[i].last_timestamp = 1789110000u - i * 60;
        rows[i].unread = i < 16;
    }
    std::vector<ui::chat::ConversationRow> extra(3);
    for (size_t i = 0; i < extra.size(); ++i)
    {
        auto& source = extra[i];
        source.id.kind = ui::chat::ConversationKind::DirectPeer;
        source.id.protocol = i ? ChatProtocolKind::Reticulum : ChatProtocolKind::MeshCore;
        source.id.primary = peer;
        source.id.secondary = i ? 0 : 7;
        if (i)
        {
            source.id.has_reticulum_destination_hash = true;
            source.id.reticulum_destination_hash[15] = static_cast<uint8_t>(i);
        }
        source.last_timestamp = rows[15].last_timestamp - i - 1;
        source.unread_count = i ? 1 : 41;
        ui::copyText(source.title, "Field");
    }
    const auto first = chat_presentation_adapters::toUiConversationId(rows[0].id);
    const auto expect = [](const ui::chat::ConversationId& selected)
    {
        lv_obj_update_layout(message_list->getObj());
        assert(message_list->getItemCount() <= 16 && chat_inbox_focus() >= 0);
        assert(message_list->getSelectedConversation() == selected);
    };
    message_list->setConversations(rows, extra);
    message_list->setSelectedConversation(rows[15].id);
    if (mode == 1)
    {
        for (const auto& source : extra)
        {
            key('n');
            expect(source.id);
        }
        key('n');
        expect(first);
    }
    else if (mode == 2)
    {
        key('2');
        key(']');
        assert(message_list->getItemCount() == 3);
        expect(extra[0].id);
    }
    else
    {
        key('2');
        expect(extra[0].id);
        key('3');
        expect(extra.back().id);
        key('1');
        expect(first);
    }
    // Live updates must retain the exact RT destination across page changes.
    message_list->setSelectedConversation(extra.back().id);
    extra.back().last_timestamp = rows.front().last_timestamp + 1;
    message_list->setConversations(rows, extra);
    expect(extra.back().id);
    for (auto& row : rows) row.unread = 0;
    for (auto& source : extra) source.unread_count = 0;
    message_list->setConversations(rows, extra);
    key(mode == 1 ? 'n' : '2');
    expect(extra.back().id);
    if (mode == 2)
    {
        key('3');
        message_list->setConversations({});
        assert(!message_list->getItemCount());
        message_list->setConversations(rows, extra);
        auto* bar = inbox_pointer();
        assert(bar && lv_buttonmatrix_has_button_ctrl(bar, 0, LV_BUTTONMATRIX_CTRL_CHECKED));
        message_list->setSelectedConversation(extra.back().id);
        key('1');
        expect(extra.back().id);
    }
}

lv_obj_t* inbox_pointer()
{
    auto* root = message_list->getObj();
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
    {
        auto* item = lv_obj_get_child(root, i);
        if (lv_obj_check_type(item, &lv_buttonmatrix_class)) return item;
    }
    return nullptr;
}

void populate_chat(int route)
{
    if (route == 3)
    {
        inbox_test_data(0);
        return;
    }

    using State = ui::chat::MessageDeliveryState;
    assert(route == 4 && conversation);
    static constexpr struct
    {
        const char* text;
        State state;
        bool unverified;
    } replies[] = {
        {"Yes. I have the map.", State::Delivered, false},
        {"Which route are you taking?", State::Received, false},
        {"South pass, then the ridge.", State::Sent, false},
        {"Follow the blue markers past the lookout. The lower path ends at the stream. "
         "Climb to the ridge and take the left fork for the shelter.",
         State::Received, false},
        {"The lookout is busy today.", State::Received, true},
        {"Can you see the red pack?", State::Received, false},
        {"At the shelter now.", State::Failed, false},
    };
    uint32_t id = 1; // Alex's first message is created by preview_chat_enter().
    const auto now = sys::epoch_seconds_now();
    const auto epoch = now >= 1577836800u ? now : 1789110000u;
    for (const auto& reply : replies)
    {
        ui::chat::MessageRow row{};
        row.ref.protocol_id = ++id;
        row.outgoing = reply.state != State::Received;
        row.sender_node_id = row.outgoing ? 0x01020304 : 0x12345678;
        row.delivery = reply.state;
        row.source_unverified = reply.unverified;
        ui::copyText(row.text, reply.text);
        assert(row.text.c_str() == std::string(reply.text));
        ui::copyText(row.time_label, std::to_string(epoch - (std::size(replies) + 1 - id) * 60).c_str());
        ui::copyText(row.sender_label, row.outgoing ? "You" : "Alex");
        conversation->addMessage(row);
    }
    lv_obj_update_layout(conversation->getMsgList());
    conversation->scrollToBottom();
}

void delivery_fixture(const std::string& state)
{
    using ui::chat::MessageDeliveryState;
    assert(conversation);
    ui::chat::MessageRow message;
    message.ref.protocol_id = 2;
    message.sender_node_id = 0x12345678;
    message.source_unverified = state == "unverified";
    message.outgoing = !message.source_unverified;
    message.delivery = message.source_unverified ? MessageDeliveryState::Received
                       : state == "queued"       ? MessageDeliveryState::Queued
                       : state == "sending"      ? MessageDeliveryState::Sending
                       : state == "sent"         ? MessageDeliveryState::Sent
                       : state == "failed"       ? MessageDeliveryState::Failed
                                                 : MessageDeliveryState::Delivered;
    ui::copyText(message.text, "Meet at the trailhead.");
    ui::copyText(message.time_label, "09:43");
    ui::copyText(message.sender_label, message.outgoing ? "You" : "Alex");
    conversation->addMessage(message);
}
