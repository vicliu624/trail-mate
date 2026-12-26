#include "platform/linux/aprs_ui_binding.h"
#include "platform/linux/aprs_runtime.h"
#include "platform/ui/aprs_runtime.h"
#include <algorithm>

namespace
{
using platform::linux_runtime::LinuxAprsRuntime;
LinuxAprsRuntime* current = nullptr;
void* current_owner = nullptr;
class RadioControl final : public platform::ui::aprs::IRadioControl
{
    static radio_link::SubmitResult unavailable() { return {radio_link::Admission::Rejected, radio_link::Error::BackendUnavailable}; }

  public:
    void snapshot(radio_link::Snapshot& out) const override
    {
        if (current) current->snapshotRadio(out);
        else out = {};
    }
    void settings(radio_link::RadioLinkSettings& out, std::uint64_t& revision) const override
    {
        out = {};
        revision = 0;
        if (current) current->radioSettings(out, revision);
    }
    radio_link::SubmitResult replaceSettings(radio_link::RequestId request, std::uint64_t revision, const radio_link::RadioLinkSettings& value) override { return current ? current->replaceRadioSettings(request, revision, value) : unavailable(); }
    radio_link::SubmitResult scan(radio_link::RequestId request, std::uint32_t duration) override { return current ? current->scan(request, duration) : unavailable(); }
    void discoverySnapshot(radio_link::DiscoverySnapshot& out) const override
    {
        out = {};
        if (current) current->snapshotDiscovery(out);
        else out.error = radio_link::Error::BackendUnavailable;
    }
    std::size_t peers(radio_link::PeerObservation* out, std::size_t capacity) const override
    {
        if (!current || !out) return 0;
        const auto rows = current->peers();
        const auto n = std::min(capacity, rows.size());
        std::copy_n(rows.data(), n, out);
        return n;
    }
    radio_link::SubmitResult connect(radio_link::RequestId request) override { return current ? current->connect(request) : unavailable(); }
    radio_link::SubmitResult disconnect(radio_link::RequestId request) override { return current ? current->disconnect(request) : unavailable(); }
    void diagnosticPath(communication::Text<256>& out) const override
    {
        out = {};
        if (!current) return;
        const auto path = current->diagnosticPath();
        out.size = static_cast<std::uint16_t>(std::min<std::size_t>(path.size(), out.bytes.size()));
        std::copy_n(path.data(), out.size, out.bytes.data());
    }
} radio_control;
} // namespace
namespace platform::linux_runtime
{
void bind_aprs_ui(void* owner, LinuxAprsRuntime* runtime)
{
    current_owner = owner;
    current = runtime;
}
void unbind_aprs_ui(void* owner)
{
    if (current_owner == owner)
    {
        current = nullptr;
        current_owner = nullptr;
    }
}
} // namespace platform::linux_runtime
namespace platform::ui::aprs
{
namespace
{
ReportPresenter report_presenter = nullptr;
}
void setReportPresenter(ReportPresenter presenter) { report_presenter = presenter; }
void presentReport(const ::aprs::ReportReceived& report, std::uint16_t seconds)
{
    if (report_presenter) report_presenter(report, seconds);
}
namespace
{
NotificationPresenter notice_presenter = nullptr;
}
void setNotificationPresenter(NotificationPresenter presenter) { notice_presenter = presenter; }
void presentNotification(const ::aprs::MessageView& message, std::uint16_t seconds)
{
    if (notice_presenter) notice_presenter(message, seconds);
}
bool available() { return current != nullptr; }
::aprs::IAprsService* service() { return current; }
IRadioControl* radio() { return current ? &radio_control : nullptr; }
} // namespace platform::ui::aprs
