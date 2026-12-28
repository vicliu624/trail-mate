#pragma once

namespace boards::heltec_v4_r8
{

struct HeltecV4R8BoardFacts
{
    const char* board_package = "boards/heltec_v4_r8";
    const char* board_id = "heltec_v4_r8_tft";
    const char* platform_family = "esp32";
    const char* product_name = "Heltec V4 R8 TFT";

    bool display_present = true;
    int display_width = 240;
    int display_height = 320;
    const char* display_driver = "st7789";
    bool buttons_present = true;
    int user_button_pin = 0;
    int aux_button_pin = 46;
    bool touch_present = true;
    const char* touch_controller = "chsc6x";
    bool lora_present = true;
    const char* lora_chip = "sx1262";
    const char* lora_front_end = "kct8103l";
    bool gnss_present = true;
    bool sd_card_present = true;
    bool psram_present = true;
    bool battery_present = true;
    bool charger_present = true;
    const char* charger = "cn3165";
    int battery_adc_pin = 1;
    bool battery_adc_pin_confirmed = true;
};

inline constexpr HeltecV4R8BoardFacts kBoardFacts{};

} // namespace boards::heltec_v4_r8
