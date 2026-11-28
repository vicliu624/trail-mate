#pragma once

#include "ui/runtime/ui_feedback.h"
#include <string>
#include <vector>

namespace test::feedback
{
struct Notice
{
    std::string text;
    ui::feedback::Severity severity;
};
std::vector<Notice>& notices();
} // namespace test::feedback
