#pragma once

#include "app/app_facade_access.h"
#include "chat/usecase/contact_service.h"
#include "ui_presentation/chat/chat_workspace_snapshot.h"
#include <cstdio>
#include <string>

namespace ui::presentation_sources
{
struct RuntimeChatNames
{
    static const char* self() { return app::configFacade().readConfig().short_name; }
    static std::string contact(uint32_t node)
    {
        return app::messagingFacade().getContactService().getContactName(node);
    }
};

// Resolve only missing labels. The contact service may consult persistent
// storage, so rows already carrying a sender must never trigger that lookup.
template <typename Names = RuntimeChatNames>
struct ChatSenderSource
{
    static std::string voice(bool outgoing, uint32_t node)
    {
        return outgoing ? std::string("You") : contactOrId(node);
    }

    template <typename Unknown>
    static std::string message(const ui::chat::MessageRow& row, const std::string& inferred, Unknown unknown)
    {
        if (row.outgoing)
        {
            const auto* self = Names::self();
            if (self && *self) return self;
            return row.sender_label.empty() ? "Me" : row.sender_label.c_str();
        }
        if (!inferred.empty() && (!row.sender_label.empty() || !row.sender_node_id)) return inferred;
        if (!row.sender_label.empty()) return row.sender_label.c_str();
        if (!row.sender_node_id) return unknown();
        return contactOrId(row.sender_node_id);
    }

  private:
    static std::string contactOrId(uint32_t node)
    {
        auto name = Names::contact(node);
        if (!name.empty()) return name;
        char id[5];
        std::snprintf(id, sizeof(id), "%04lX", static_cast<unsigned long>(node & 0xFFFFU));
        return id;
    }
};
} // namespace ui::presentation_sources
