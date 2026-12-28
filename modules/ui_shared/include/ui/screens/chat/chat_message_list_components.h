/**
 * @file chat_message_list_components.h
 * @brief Chat message list screen (explicit architecture version)
 */

#pragma once

#if defined(ARDUINO_T_WATCH_S3)
#include "../chat_watch/chat_message_list_components_watch.h"
#else

#include "chat/domain/chat_types.h"
#include "chat_message_list_input.h"
#include "lvgl.h"
#include "ui/components/floating_search_box.h"
#include "ui/widgets/top_bar.h"
#include "ui_presentation/chat/chat_workspace_model.h"
#include <string>
#include <vector>

namespace chat
{
namespace ui
{

class ChatMessageListScreen
{
  public:
    using ListId = ::ui::chat::ConversationId;

    enum class ActionIntent
    {
        SelectConversation,
        ShowInfo,
        PingDestination,
        DeleteConversation,
        Back
    };

    explicit ChatMessageListScreen(lv_obj_t* parent);
    ~ChatMessageListScreen();

    void setConversations(const std::vector<chat::ConversationMeta>& convs,
                          const std::vector<::ui::chat::ConversationRow>& extra = {});
    void setSelectedConversation(const ::chat::ConversationId& conv);
    // A false-ready chat snapshot is not an empty inbox. Keep that transient
    // projection distinct from a successfully loaded list with zero rows.
    void setDataLoading(bool loading);
    void updateBatteryFromBoard();

    void setSelected(int index);
    void setSelectedConversation(const ListId& conv);
    bool tryGetSelectedConversation(ListId* conv) const;
    ListId getSelectedConversation() const;

    void bindWorkspace(const ::ui::chat::ChatWorkspaceModel& model) { workspace_ = &model; }
    void setActionCallback(void (*cb)(ActionIntent intent,
                                      const ListId& conv,
                                      void*),
                           void* user_data);

    bool isAlive() const { return guard_ && guard_->alive; }

    lv_obj_t* getObj() const { return container_; }
    lv_obj_t* getDirectButton() const { return direct_btn_; }
    lv_obj_t* getBroadcastButton() const { return broadcast_btn_; }
    lv_obj_t* getTeamButton() const { return team_btn_; }
    lv_obj_t* getBackButton() const { return top_bar_.back_btn; }
    lv_obj_t* getListBackButton() const { return list_back_btn_; }
    size_t getItemCount() const { return items_.size(); }
    size_t getNavigationCount() const { return items_.size() + (next_btn_ != nullptr) + (previous_btn_ != nullptr); }
    lv_obj_t* getNavigationButton(size_t index) const;
    lv_obj_t* getItemButton(size_t index) const;
    int getSelectedIndex() const { return selected_index_; }
    bool isFilterPanelVisible() const { return filter_panel_visible_; }
    void setInboxMenuOpen(bool open);
    bool openSelectedActionMenu();

  private:
    struct LifetimeGuard
    {
        bool alive = false;
        int pending_async = 0;
    };

    struct ActionPayload
    {
        LifetimeGuard* guard = nullptr;
        void (*action_cb)(ActionIntent intent,
                          const ListId& conv,
                          void*) = nullptr;
        void* user_data = nullptr;
        ActionIntent intent = ActionIntent::SelectConversation;
        ListId conv{};
    };

    enum class FilterMode
    {
        Direct,
        Broadcast,
        Team,
        All
    };

    enum class ModalCommand
    {
        Chat,
        Info,
        PingDestination,
        Delete,
        Cancel
    };

    struct ModalButtonContext
    {
        ChatMessageListScreen* screen = nullptr;
        ModalCommand command = ModalCommand::Cancel;
    };

    lv_obj_t* container_ = nullptr;
    ::ui::widgets::TopBar top_bar_{};
    lv_obj_t* filter_panel_ = nullptr;
    lv_obj_t* list_panel_ = nullptr;
    lv_obj_t* direct_btn_ = nullptr;
    lv_obj_t* broadcast_btn_ = nullptr;
    lv_obj_t* team_btn_ = nullptr;
    lv_obj_t* list_back_btn_ = nullptr;
    lv_obj_t* next_btn_ = nullptr;
    lv_obj_t* previous_btn_ = nullptr;
    static constexpr size_t kPageSize = 16;
    size_t page_offset_ = 0;
    size_t filtered_count_ = 0;
    size_t unread_end_ = 0;
    size_t most_unread_ = 0;
    lv_obj_t* action_menu_modal_ = nullptr;
    lv_obj_t* delete_confirm_modal_ = nullptr;
    lv_group_t* modal_group_ = nullptr;
    lv_group_t* modal_prev_group_ = nullptr;
    ListId modal_conv_{};
    ModalButtonContext modal_button_contexts_[5]{};

    int selected_index_ = -1;
    FilterMode filter_mode_ =
#if defined(TRAIL_MATE_CARDPUTER_ZERO_LINUX)
        FilterMode::All;
#else
        FilterMode::Direct;
#endif
    bool filter_panel_visible_ = true;
    bool data_loading_ = false;
    char search_query_[32] = {};
    ::ui::components::floating_search_box::State search_box_{};

    void (*action_cb_)(ActionIntent intent,
                       const ListId& conv,
                       void*) = nullptr;
    void* action_cb_user_data_ = nullptr;
    const ::ui::chat::ChatWorkspaceModel* workspace_ = nullptr;
    bool supports(const ListId& id, ::ui::chat::ConversationCommand action) const
    {
        return workspace_ && workspace_->supports(id, action);
    }

    struct MessageItem
    {
        ListId conv{};
        lv_obj_t* btn = nullptr;
        lv_obj_t* name_label = nullptr;
        lv_obj_t* preview_label = nullptr;
        lv_obj_t* time_label = nullptr;
        lv_obj_t* unread_label = nullptr;
    };

    // The existing row widget consumes ConversationMeta for its labels only.
    // All selection, filtering and dispatch use the full list identity.
    struct ListRow
    {
        chat::ConversationMeta display;
        ListId key{};
        ListId identity() const;
    };
    std::vector<MessageItem> items_;
    std::vector<ListRow> convs_;

    LifetimeGuard* guard_ = nullptr;
    message_list::input::Controller input_controller_{};

    void rebuildList();
    void rebuildPage(size_t offset, const ListId* preferred);
    static void change_page_cb(lv_event_t* event);
    bool updateListInPlace();
    lv_obj_t* inbox_strip() const;
    void inbox_build_tools();
    void inbox_filter(std::vector<const ListRow*>& rows);
    void inbox_action(unsigned id);
    static void inbox_action_cb(lv_event_t* e);
    void updateListItem(size_t index, const chat::ConversationMeta& conv);
    void updateFilterHighlight();
    void setFilterMode(FilterMode mode);
    bool searchActive() const;
    bool conversationMatchesSearch(const ListRow& row) const;
    void buildFilteredConversations(std::vector<const ListRow*>& out);
    void openSearchModal();
    void toggleFilterPanel();
    void applyFilterPanelVisibility();

    static void item_event_cb(lv_event_t* e);
    static void list_back_event_cb(lv_event_t* e);
    static void item_focused_cb(lv_event_t* e);
    static void filter_click_cb(lv_event_t* e);
    static void page_shortcut_cb(lv_event_t* e);
    static void search_apply_cb(const char* text, void* user_data);
    static void search_clear_cb(void* user_data);
    static void search_cancel_cb(void* user_data);
    static void action_menu_button_cb(lv_event_t* e);
    static void action_menu_key_cb(lv_event_t* e);
    static void delete_confirm_cb(lv_event_t* e);
    static void delete_cancel_cb(lv_event_t* e);
    static void modal_bg_key_cb(lv_event_t* e);
    static void async_action_cb(void* user_data);
    static void on_root_deleted(lv_event_t* e);
    static void handle_back(void* user_data);

    void handle_root_deleted();
    void openActionMenu(const ListId& conv);
    void openDeleteConfirm(const ListId& conv);
    void closeActionMenu();
    void closeDeleteConfirm();
    void closeModal(lv_obj_t*& modal);
    void prepareModalGroup();
    void restoreModalGroup();
    bool isModalOpen() const;
    void schedule_action_async(ActionIntent intent, const ListId& conv);
};

} // namespace ui
} // namespace chat

#endif
