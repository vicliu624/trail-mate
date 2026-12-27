#pragma once

#include "lvgl.h"

namespace ui::support
{
// UI-thread only. Keep at a stable address and cancel before resetting the
// owning page. No separate queue, payload allocation or permanent timer.
template <void (*Run)()>
class DeferredUiCall
{
  public:
    DeferredUiCall() = default;
    DeferredUiCall(const DeferredUiCall&) = delete;
    DeferredUiCall& operator=(const DeferredUiCall&) = delete;

    bool request()
    {
        if (!pending_) pending_ = lv_async_call(dispatch, this) == LV_RESULT_OK;
        return pending_;
    }

    void cancel()
    {
        if (!pending_) return;
        pending_ = false;
        lv_async_call_cancel(dispatch, this);
    }

  private:
    bool pending_ = false;
    static void dispatch(void* context)
    {
        auto& self = *static_cast<DeferredUiCall*>(context);
        self.pending_ = false;
        Run();
    }
};
} // namespace ui::support
