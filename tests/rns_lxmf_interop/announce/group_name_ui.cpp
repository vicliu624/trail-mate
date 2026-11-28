#include "chat/domain/reticulum_group_name.h"
#include <cassert>
#include <string>
#include <utility>
#include <vector>

struct lv_event_t
{
};
struct Textarea
{
    std::string value;
} name, destination, key;
struct
{
    Textarea* reticulum_group_name_textarea = &name;
    Textarea* reticulum_group_destination_textarea = &destination;
    Textarea* reticulum_group_key_textarea = &key;
} g_contacts_state;
bool group_validation_passed = false;
std::string error;
const char* lv_textarea_get_text(Textarea* textarea) { return textarea->value.c_str(); }
void show_reticulum_group_error(const char* message) { error = message; }
#include "group_input.inc"
int main()
{
    const std::string ten_chinese = u8"中文中文中文中文中文";
    std::string seven_emoji;
    for (unsigned count = 0; count < 7; ++count) seven_emoji += u8"🥾";
    const std::vector<std::pair<std::string, bool>> cases{
        {std::string(31, 'a'), true}, {std::string(32, 'a'), false}, {ten_chinese, true}, {ten_chinese + "a", true}, {ten_chinese + u8"中", false}, {"", false}, {"\xe4\xb8", false}, {"\xc0\x80", false}, {"\xed\xa0\x80", false}, {seven_emoji + "abc", true}, {seven_emoji + u8"🥾", false}};
    for (const auto& item : cases)
    {
        name.value = item.first;
        error.clear();
        group_validation_passed = false;
        on_reticulum_group_save_clicked(nullptr);
        assert(group_validation_passed == item.second);
        assert(error.empty() == item.second);
    }
}
