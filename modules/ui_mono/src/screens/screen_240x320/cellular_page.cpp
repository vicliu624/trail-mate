#include "cellular_page_internal.h"

#include "ui/mono/screens/screen_240x320/cellular_page.h"
#include "ui/mono/screens/screen_240x320/page_layout.h"

#include "ui/app_runtime.h"

#include <cstdio>
#include <cstdlib>
#include <new>

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

namespace ui::mono::screens::screen_240x320::cellular_page
{
namespace detail
{
namespace
{

State* s_state = nullptr;
bool s_state_allocation_failed_logged = false;

// Hold a draft only while the Messaging app is closed. No address or message
// content is saved to flash by this view.
struct Draft
{
    char recipient[sizeof(State::sms_recipient)]{};
    char text[sizeof(State::sms_body)]{};
};
Draft* draft = nullptr;

State* allocateState()
{
#if defined(ESP_PLATFORM)
    void* const storage = heap_caps_malloc(sizeof(State), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void* const storage = std::malloc(sizeof(State));
#endif
    return storage ? new (storage) State{} : nullptr;
}

bool ensureState()
{
    if (s_state != nullptr)
    {
        return true;
    }

    s_state = allocateState();
    if (s_state != nullptr)
    {
        return true;
    }

    if (!s_state_allocation_failed_logged)
    {
        s_state_allocation_failed_logged = true;
        std::printf("[UI][Cellular] page enter denied reason=psram_state_alloc bytes=%u\n",
                    static_cast<unsigned>(sizeof(State)));
    }
    return false;
}

void releaseState()
{
    if (s_state == nullptr)
    {
        return;
    }

    s_state->~State();
#if defined(ESP_PLATFORM)
    heap_caps_free(s_state);
#else
    std::free(s_state);
#endif
    s_state = nullptr;
}

void rebuildTimer(lv_timer_t*)
{
    state().rebuild_timer = nullptr;
    rebuildPage(state().page);
}

::ui::skin::Route layoutRoute(Page page)
{
    using ::ui::skin::Route;
    switch (page)
    {
    case Page::Phone:
    case Page::CallSettings:
    case Page::Recents:
    case Page::BlockNumber:
    case Page::Blocked:
    case Page::Recordings:
    case Page::Recording:
    case Page::DeleteRecording:
        return Route::CellularPhone;
    case Page::Messages:
    case Page::SmsSettings:
    case Page::Sms:
    case Page::Inbox:
        return Route::CellularSms;
    case Page::Email:
        return Route::CellularEmail;
    case Page::RadioSettings:
        return Route::CellularRadioSettings;
    case Page::MailSettings:
        return Route::CellularMailSettings;
    case Page::Wireless:
    case Page::Voicemail:
    case Page::Airplane:
        return Route::CellularStatus;
    }
    return Route::Invalid;
}

void createBase(Page page)
{
    State& current = state();
    current.page = page;
    current.field_count = 0;
    current.button_count = 0;
    current.editing_field = false;
    current.rendered_count = 0;
    current.empty_label = nullptr;
    current.inbox_text = nullptr;
    current.root = lv_obj_create(current.parent);
    lv_obj_set_pos(current.root, 0, 0);
    lv_obj_set_size(current.root, kScreenWidth, kScreenHeight);
    stylePaper(current.root);

    const char* title = "Phone";
    if (page == Page::CallSettings) title = "Call settings";
    if (page == Page::SmsSettings) title = "SMS settings";
    if (page == Page::Recents) title = "Recent calls";
    if (page == Page::BlockNumber) title = "Block number";
    if (page == Page::Blocked) title = "Blocked";
    if (page == Page::Recordings) title = "Voice messages";
    if (page == Page::Recording) title = "Voice message";
    if (page == Page::DeleteRecording) title = "Delete";
    if (page == Page::Messages) title = "Messages";
    if (page == Page::Sms) title = "New message";
    if (page == Page::Inbox) title = "Message";
    if (page == Page::Email) title = "Mail";
    if (page == Page::Wireless) title = "Wireless";
    if (page == Page::Voicemail) title = "Voicemail";
    if (page == Page::Airplane) title = "Airplane mode";
    if (page == Page::RadioSettings) title = "Mobile settings";
    if (page == Page::MailSettings) title = "Mail account";
    const bool menu = page != Page::Airplane && page != Page::BlockNumber && page != Page::DeleteRecording;
    current.title = titleTab(current.root, title, menu);
    current.page_label = createText(current.root, 88, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(current.page_label, 144, 6);

    for (size_t index = 0; index < kMaxLines; ++index)
    {
        current.lines[index] = createText(current.root, kContentWidth);
    }

    current.notice = createText(current.root, kContentWidth);
    lv_obj_set_pos(current.notice, kMargin, 239);
    current.bar = page_layout::create_controls(current.root, layoutRoute(page));
}

} // namespace

State& state()
{
    return *s_state;
}

bool pageTransitionPending()
{
    return s_state && s_state->rebuild_timer;
}

void refreshOpenPage()
{
    // Never rebuild the widget tree or replace text fields on a modem event.
    if (s_state && !pageTransitionPending() && valid(s_state->root)) renderStatus();
}

void destroyPage()
{
    if (s_state == nullptr)
    {
        return;
    }
    State& current = state();
    current.menu.reset();
    if (current.rebuild_timer != nullptr)
    {
        lv_timer_del(current.rebuild_timer);
        current.rebuild_timer = nullptr;
    }
    if (valid(current.root))
    {
        // Detach the group while every label still exists. Otherwise LVGL
        // refocuses a sibling as it deletes each focused child.
        restoreApplicationGroup();
        lv_obj_del(current.root);
    }
    current.root = nullptr;
}

void scheduleRebuild(Page page)
{
    State& current = state();
    current.page = page;
    if (current.rebuild_timer == nullptr)
    {
        current.rebuild_timer = lv_timer_create(rebuildTimer, 1, nullptr);
        if (current.rebuild_timer != nullptr)
        {
            lv_timer_set_repeat_count(current.rebuild_timer, 1);
        }
    }
}

void navigateTo(Page page)
{
    State& current = state();
    if (page == current.page)
    {
        return;
    }

    current.notice_text[0] = '\0';
    // A shortcut to a visible ancestor (e.g. SMS -> Inbox -> Reply)
    // returns there without creating a navigation cycle.
    for (size_t index = 0; index < current.page_history_count; ++index)
    {
        if (current.page_history[index] == page)
        {
            current.page_history_count = index;
            scheduleRebuild(page);
            return;
        }
    }

    if (current.page_history_count < kMaxPageHistory)
    {
        current.page_history[current.page_history_count++] = current.page;
    }
    else
    {
        // Preserve the immediate return target when navigation exceeds the
        // fixed allocation. Cellular page history is intentionally bounded
        // because it lives alongside form drafts on an ESP target.
        for (size_t index = 1; index < kMaxPageHistory; ++index)
        {
            current.page_history[index - 1] = current.page_history[index];
        }
        current.page_history[kMaxPageHistory - 1] = current.page;
    }
    scheduleRebuild(page);
}

bool navigateBack()
{
    State& current = state();
    current.editing_field = false;
    if (app_g != nullptr)
    {
        lv_group_set_editing(app_g, false);
    }
    if (current.page_history_count == 0)
    {
        return false;
    }

    const Page parent = current.page_history[--current.page_history_count];
    current.notice_text[0] = '\0';
    scheduleRebuild(parent);
    return true;
}

void rebuildPage(Page page)
{
    State& current = state();
    current.menu.reset();
    storeFieldValues();
    restoreApplicationGroup();
    if (valid(current.root))
    {
        lv_obj_del(current.root);
    }
    createBase(page);

    switch (page)
    {
    case Page::Phone:
        buildPhonePage();
        break;
    case Page::CallSettings:
        buildCallSettingsPage();
        break;
    case Page::SmsSettings:
        buildSmsSettingsPage();
        break;
    case Page::Recents:
        buildRecentsPage();
        break;
    case Page::BlockNumber:
    case Page::Blocked:
    case Page::Recordings:
    case Page::Recording:
    case Page::DeleteRecording:
        buildLibraryPage();
        break;
    case Page::Messages:
        buildMessagesPage();
        break;
    case Page::Sms:
        buildSmsPage();
        break;
    case Page::Inbox:
        buildInboxPage();
        break;
    case Page::Email:
        buildEmailPage();
        break;
    case Page::Wireless:
        buildWirelessPage();
        break;
    case Page::Voicemail:
        buildVoicemailPage();
        break;
    case Page::Airplane:
        buildAirplanePage();
        break;
    case Page::RadioSettings:
        buildRadioSettingsPage();
        break;
    case Page::MailSettings:
        buildMailSettingsPage();
        break;
    }

    setText(current.notice, current.notice_text);
    renderStatus();
    buildActionMenu();
    if (current.field_count)
    {
        const size_t index = page == Page::Sms && current.focus_reply ? 1 : 0;
        current.focus_reply = false;
        lv_group_focus_obj(current.fields[index].textarea);
    }
    else if (current.button_count)
    {
        for (size_t index = 0; index < current.button_count; ++index)
        {
            auto* object = current.buttons[index].object;
            if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) continue;
            lv_group_focus_obj(object);
            break;
        }
    }
}

} // namespace detail

bool wantsNumberKeys()
{
    if (!detail::s_state || !app_g || lv_group_get_default() != app_g || ui_is_overlay_active()) return false;
    const auto& page = detail::state();
    if (page.menu.isOpen() || detail::pageTransitionPending()) return false;
    if (page.page == detail::Page::Phone) return true;
    if (!page.editing_field || !page.field_count) return false;
    const auto* focus = lv_group_get_focused(app_g);
    return (page.page == detail::Page::Sms && focus == page.fields[0].textarea) ||
           (page.page == detail::Page::SmsSettings && focus == page.fields[0].textarea);
}

static void openPage(lv_obj_t* parent, detail::Page page)
{
    if (detail::s_state) exit(parent);
    if (parent == nullptr || !detail::ensureState())
    {
        return;
    }

    detail::State& current = detail::state();
    current.parent = parent;
    current.port = cellularPort();
    if (current.port != nullptr)
    {
        current.port->readSettings(current.settings);
        detail::copyText(current.email_recipient,
                         sizeof(current.email_recipient),
                         current.settings.smtp_default_recipient);
    }
    if (page == detail::Page::Messages && detail::draft)
    {
        detail::copyText(current.sms_recipient, sizeof(current.sms_recipient), detail::draft->recipient);
        detail::copyText(current.sms_body, sizeof(current.sms_body), detail::draft->text);
        delete detail::draft;
        detail::draft = nullptr;
    }
    detail::rebuildPage(page);
}

void enter(lv_obj_t* parent) { openPage(parent, detail::Page::Phone); }
void enterMessages(lv_obj_t* parent) { openPage(parent, detail::Page::Messages); }
void enterMail(lv_obj_t* parent) { openPage(parent, detail::Page::Email); }
void enterWireless(lv_obj_t* parent) { openPage(parent, detail::Page::Wireless); }

void exit(lv_obj_t*)
{
    if (!detail::s_state) return;
    auto& current = detail::state();
    detail::storeFieldValues();
    if (current.port && current.page == detail::Page::Recording) current.port->stopPlayback();
    if (current.sms_recipient[0] || current.sms_body[0])
    {
        if (!detail::draft) detail::draft = new (std::nothrow) detail::Draft;
        if (detail::draft)
        {
            detail::copyText(detail::draft->recipient, sizeof(detail::draft->recipient), current.sms_recipient);
            detail::copyText(detail::draft->text, sizeof(detail::draft->text), current.sms_body);
        }
    }
    detail::destroyPage();
    detail::releaseState();
}

} // namespace ui::mono::screens::screen_240x320::cellular_page
