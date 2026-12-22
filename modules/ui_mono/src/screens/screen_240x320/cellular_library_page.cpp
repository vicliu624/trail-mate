#include "cellular_page_internal.h"
#include "platform/ui/time_runtime.h"

#include <cstring>
#include <ctime>

namespace ui::mono::screens::screen_240x320::cellular_page::detail
{
namespace
{

constexpr size_t kMaxBlocked = 20;
constexpr size_t kMaxRecordings = 10;

void voiceTime(size_t offset, char* result, size_t size)
{
    uint32_t utc = 0;
    if (state().port && state().port->readVoiceTime(offset, utc) && utc)
    {
        const auto local = ::platform::ui::time::apply_timezone_offset_for_utc(utc);
        std::tm date{};
#if defined(_WIN32)
        const bool ok = gmtime_s(&date, &local) == 0;
#else
        const bool ok = gmtime_r(&local, &date) != nullptr;
#endif
        if (ok && std::strftime(result, size, "%Y-%m-%d %H:%M", &date)) return;
    }
    copyText(result, size, "Time unavailable");
}

bool readEntry(size_t index, char* value, size_t capacity)
{
    auto& current = state();
    value[0] = '\0';
    if (!current.port) return false;
    if (current.page == Page::Blocked) return current.port->readBlocked(index, value, capacity);
    return current.port->readRecording(index, value, capacity);
}

size_t recordingIndex()
{
    // Offsets can change when a call arrives during the delete confirmation.
    // Never apply a destructive operation to the replacement at an old index.
    auto& current = state();
    for (size_t i = 0; i < kMaxRecordings; ++i)
    {
        if (!readEntry(i, current.scratch, sizeof(current.scratch))) break;
        if (std::strcmp(current.scratch, current.selected_recording) == 0) return i;
    }
    return kMaxRecordings;
}

void listControls()
{
    auto& current = state();
    const bool blocked = current.page == Page::Blocked;
    current.library_dirty = true;
    lineAt(0, 35);
    rule(55);
    for (size_t i = 0; i < kHistoryRows; ++i)
    {
        addRow("", blocked ? ButtonAction::Unblock : ButtonAction::OpenRecording, 57 + i * 36, 36, i, !blocked);
        auto& row = current.buttons[i];
        lv_obj_set_width(row.label, kContentWidth - 8);
        lv_obj_set_style_border_side(row.object, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
        lv_obj_set_style_border_width(row.object, 1, LV_PART_MAIN);
    }
    current.empty_label = createText(current.root, kContentWidth, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_pos(current.empty_label, kMargin, 125);
    setText(current.empty_label, blocked ? "No blocked numbers" : "No voice messages");
    addSoftkey("Next", ButtonAction::NextPage);
    addSoftkey("Back", ButtonAction::Back);
}

void renderList()
{
    auto& current = state();
    if (!current.library_dirty && current.library_revision == current.status.library_revision) return;
    current.library_dirty = false;
    current.library_revision = current.status.library_revision;
    const bool blocked = current.page == Page::Blocked;
    const size_t limit = blocked ? kMaxBlocked : kMaxRecordings;
    size_t total = 0;
    while (total < limit && readEntry(total, current.scratch, sizeof(current.scratch))) ++total;
    while (current.library_start && current.library_start >= total) current.library_start -= kHistoryRows;
    for (size_t i = 0; i < kHistoryRows; ++i)
    {
        auto& name = current.list_values[i];
        const size_t index = current.library_start + i;
        const bool present = index < total && readEntry(index, name, sizeof(name));
        auto& row = current.buttons[i];
        showRow(row, present);
        if (!present) continue;
        if (blocked) setText(row.label, name);
        else
        {
            const bool identified = current.port->readVoiceSender(index, current.scratch, sizeof(current.scratch));
            setText(row.label, identified && current.scratch[0] ? current.scratch : "Private number");
            voiceTime(index, current.scratch, sizeof(current.scratch));
            setText(row.secondary, current.scratch);
        }
    }
    showRow(current.buttons[kHistoryRows], total > kHistoryRows);
    if (!total)
    {
        lv_obj_remove_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
        setLine(0, "%s", blocked ? "Blocked callers" : "Inbox");
    }
    else
    {
        lv_obj_add_flag(current.empty_label, LV_OBJ_FLAG_HIDDEN);
        setLine(0, "%-21s %u / %u", blocked ? "Select to unblock" : "Inbox",
                static_cast<unsigned>(current.library_start / kHistoryRows + 1),
                static_cast<unsigned>((total + kHistoryRows - 1) / kHistoryRows));
    }
}

void showName(const char* text)
{
    lineAt(1, 95, text);
    auto* label = state().lines[1];
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(label, 48);
}

} // namespace

void buildLibraryPage()
{
    auto& current = state();
    if (current.page == Page::Blocked || current.page == Page::Recordings)
    {
        listControls();
        return;
    }
    const bool block = current.page == Page::BlockNumber;
    const bool playback = current.page == Page::Recording;
    lineAt(0, 56, block ? "Block this number?" : playback ? "From"
                                                          : "Delete this voice message?");
    rule(82);
    showName(block ? current.phone_number : current.selected_sender[0] ? current.selected_sender
                                                                       : "Private number");
    if (!block) lineAt(3, 135, current.selected_time);
    if (playback)
    {
        lineAt(2, 168);
        addSoftkey("Play", ButtonAction::TogglePlayback);
        addSoftkey("Back", ButtonAction::Back);
        return;
    }
    lineAt(2, 157, block ? "Future calls from this" : "This cannot be undone.");
    if (block) lineAt(3, 177, "number will be rejected.");
    addSoftkey("Cancel", ButtonAction::Back);
    addSoftkey(block ? "Block" : "Delete", block ? ButtonAction::ConfirmBlock : ButtonAction::ConfirmDelete);
}

void renderLibraryStatus()
{
    auto& current = state();
    const auto& status = current.status;
    if (current.page == Page::Recordings && current.delete_requested)
    {
        if (current.library_revision != status.library_revision && recordingIndex() == kMaxRecordings)
        {
            current.delete_requested = false;
            setNotice("Voice message deleted");
        }
        else if (status.last_event[0] && std::strcmp(current.previous_event, status.last_event))
            setNotice("%s", status.last_event);
    }
    if (current.page == Page::Blocked || current.page == Page::Recordings) renderList();
    else if (current.page == Page::Recording)
    {
        setText(current.buttons[0].label, status.playing ? "Stop" : "Play");
        const bool feedback = current.playback_requested && status.last_event[0] &&
                              std::strcmp(current.previous_event, status.last_event);
        setLine(2, "%s", status.playing ? "Playing..." : feedback ? status.last_event
                                                                  : "Ready to play");
    }
}

void runLibraryAction(ButtonAction action)
{
    auto& current = state();
    auto& port = *current.port;
    switch (action)
    {
    case ButtonAction::GoBlockNumber:
        if (!current.phone_number[0]) setNotice("Enter a number to block");
        else if (port.isBlocked(current.phone_number)) setNotice("Number already blocked");
        else navigateTo(Page::BlockNumber);
        break;
    case ButtonAction::ConfirmBlock:
        if (!port.setBlocked(current.phone_number, true)) setNotice("Could not block number");
        else
        {
            navigateBack();
            setNotice("Number blocked");
        }
        break;
    case ButtonAction::GoBlocked:
    case ButtonAction::GoRecordings:
        current.library_start = 0;
        navigateTo(action == ButtonAction::GoBlocked ? Page::Blocked : Page::Recordings);
        break;
    case ButtonAction::Unblock:
        if (current.selected_offset >= kHistoryRows || !port.setBlocked(current.list_values[current.selected_offset], false))
            setNotice("Could not unblock number");
        else
        {
            setNotice("Number unblocked");
            scheduleRebuild(current.page);
        }
        break;
    case ButtonAction::OpenRecording:
    {
        if (current.selected_offset >= kHistoryRows) return;
        current.delete_requested = false;
        current.playback_requested = false;
        copyText(current.selected_recording, sizeof(current.selected_recording), current.list_values[current.selected_offset]);
        const auto index = recordingIndex();
        if (index == kMaxRecordings)
        {
            setNotice("Message no longer listed");
            return;
        }
        if (!port.readVoiceSender(index, current.selected_sender, sizeof(current.selected_sender)))
            current.selected_sender[0] = '\0';
        voiceTime(index, current.selected_time, sizeof(current.selected_time));
        navigateTo(Page::Recording);
        break;
    }
    case ButtonAction::CallSender:
    {
        const char* number = current.selected_sender;
        if (*number == '+') ++number;
        if (!*number || number[std::strspn(number, "0123456789")])
        {
            setNotice("No callback number");
            return;
        }
        port.stopPlayback();
        copyText(current.phone_number, sizeof(current.phone_number), current.selected_sender);
        navigateTo(Page::Phone);
        setNotice("Check number, then Call");
        break;
    }
    case ButtonAction::TogglePlayback:
    case ButtonAction::ConfirmDelete:
    {
        if (current.status.playing)
        {
            if (action == ButtonAction::ConfirmDelete) setNotice("Stop playback first");
            else setNotice(port.stopPlayback() ? "" : "Could not stop playback");
            break;
        }
        const size_t index = recordingIndex();
        if (index == kMaxRecordings) setNotice("Message no longer listed");
        else if (action == ButtonAction::TogglePlayback)
        {
            copyText(current.previous_event, sizeof(current.previous_event), current.status.last_event);
            current.playback_requested = port.playRecording(index);
            setNotice(current.playback_requested ? "" : "Playback unavailable");
        }
        else if (!port.deleteRecording(index)) setNotice("Could not delete message");
        else
        {
            current.delete_requested = true;
            copyText(current.previous_event, sizeof(current.previous_event), current.status.last_event);
            navigateTo(Page::Recordings);
            setNotice("Delete requested");
        }
        break;
    }
    case ButtonAction::AskDelete:
        if (current.status.playing) setNotice("Stop playback first");
        else
        {
            if (current.playback_requested) port.stopPlayback();
            navigateTo(Page::DeleteRecording);
        }
        break;
    case ButtonAction::PreviousPage:
    case ButtonAction::NextPage:
        if (action == ButtonAction::NextPage)
        {
            const auto next = current.library_start + kHistoryRows;
            current.library_start = readEntry(next, current.scratch, sizeof(current.scratch)) ? next : 0;
        }
        else if (current.library_start) current.library_start -= kHistoryRows;
        current.notice_text[0] = '\0';
        scheduleRebuild(current.page);
        break;
    default:
        return;
    }
    if (!pageTransitionPending()) renderStatus();
}

} // namespace ui::mono::screens::screen_240x320::cellular_page::detail
