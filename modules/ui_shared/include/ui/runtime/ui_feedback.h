#pragma once

#include <stdint.h>

namespace ui::feedback
{

enum class Severity : uint8_t
{
    Info,
    Success,
    Warning,
    Error
};

struct NoticeIntent
{
    const char* text = "";
    uint32_t duration_ms = 3000;
    Severity severity = Severity::Info;
    // Already localized title and raw preview separated by a newline.
    // A zero duration keeps an incoming message until dismissal.
    bool incoming = false;
    // Optional owner-supplied id. The existing feedback queue carries only
    // the ticket, never a borrowed pointer to conversation or widget state.
    uint32_t incoming_id = 0;
};

class IFeedbackPresenter
{
  public:
    virtual ~IFeedbackPresenter() = default;

    virtual void init() = 0;
    virtual void show_notice(const NoticeIntent& intent) = 0;
    virtual void hide_notice() = 0;
};

void set_presenter(IFeedbackPresenter* presenter);
IFeedbackPresenter& presenter();

void init();
bool is_ready();
bool show_notice(const NoticeIntent& intent);
bool show_notice(const char* text, uint32_t duration_ms = 3000);
bool hide_notice();

} // namespace ui::feedback
