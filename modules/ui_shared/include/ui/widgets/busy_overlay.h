#pragma once

#include "ui/theme/layout.h"

namespace ui::widgets::busy_overlay
{

void show(const char* title, const char* detail = nullptr);
void update(const char* title, const char* detail = nullptr);
void set_progress(int progress_percent, ::ui::skin::Route route = ::ui::skin::Route::Invalid);
void hide();
bool visible();

} // namespace ui::widgets::busy_overlay
