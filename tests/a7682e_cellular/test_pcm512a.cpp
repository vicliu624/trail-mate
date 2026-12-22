#include "platform/ui/airplane_mode.h"

int main()
{
    return platform::ui::airplane_mode::active() ? 1 : 0;
}
