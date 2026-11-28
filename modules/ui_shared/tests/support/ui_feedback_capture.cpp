#include "ui_feedback_capture.h"

namespace test::feedback
{
std::vector<Notice>& notices()
{
    static std::vector<Notice> value;
    return value;
}
} // namespace test::feedback

namespace ui::feedback
{
// Capture the existing UI boundary; no LVGL lifetime is needed by model tests.
bool show_notice(const NoticeIntent& intent)
{
    test::feedback::notices().push_back({intent.text ? intent.text : "", intent.severity});
    return true;
}
bool show_notice(const char* text, uint32_t duration_ms)
{
    return show_notice({text, duration_ms, Severity::Info});
}
} // namespace ui::feedback
