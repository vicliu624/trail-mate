/**
 * @file    heltec_v4_r8_board.h
 * @brief   Heltec V4 R8 TFT board interface.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-08
 * @note    Owns board-specific display, radio front-end, and GNSS behavior.
 */

#pragma once

#include <Arduino.h>
#include <RadioLib.h>
#include "board/BoardBase.h"
#include "board/GpsBoard.h"
#include "board/LoraBoard.h"
#include "board/SdBoard.h"
#include "board/TLoRaPagerTypes.h"
#include "display/DisplayInterface.h"
#include "pins_arduino.h"
#include "platform/esp/arduino_common/gps/GPS.h"
#include "sys/bus_access_scope.h"

namespace boards::heltec_v4_r8
{

class HeltecV4R8Board final : public BoardBase,
                              public LoraBoard,
                              public GpsBoard,
                              public SdBoard,
                              public LilyGo_Display,
                              public LilyGoDispArduinoSPI
{
  public:
    static HeltecV4R8Board& instance();

    uint32_t begin(uint32_t disable_hw_init = 0) override;
    void wakeUp() override;
    void handlePowerButton() override;
    void softwareShutdown() override;
    void setBrightness(uint8_t level) override;
    uint8_t getBrightness() override;
    bool hasKeyboard() override;
    bool hasTouch() override;
    uint8_t getPoint(int16_t* x, int16_t* y, uint8_t count) override;
    void keyboardSetBrightness(uint8_t level) override;
    uint8_t keyboardGetBrightness() override;
    bool isRTCReady() const override;
    bool isCharging() override;
    int getBatteryLevel() override;
    bool isSDReady() const override;
    bool isCardReady() override;
    bool installSD() override;
    bool ensureSDReady() override;
    void uninstallSD() override;
    bool hasGPSHardware() const override;
    void vibrator() override;
    void stopVibrator() override;
    void playMessageTone() override;
    void setMessageToneVolume(uint8_t volume_percent) override;
    uint8_t getMessageToneVolume() const override;

    void setRotation(uint8_t rotation) override;
    uint8_t getRotation() override;
    void pushColors(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                    uint16_t* color) override;
    DisplayTransferResult transferPixels(uint16_t x1, uint16_t y1,
                                         uint16_t x2, uint16_t y2,
                                         uint16_t* color) override;
    bool pushColorsResult(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                          uint16_t* color) override;
    uint16_t width() override;
    uint16_t height() override;
    bool useDMA() override;

    bool isRadioOnline() const override;
    int transmitRadio(const uint8_t* data, size_t len) override;
    int startRadioReceive() override;
    uint32_t getRadioIrqFlags() override;
    int getRadioPacketLength(bool update) override;
    int readRadioData(uint8_t* buffer, size_t len) override;
    void clearRadioIrqFlags(uint32_t flags) override;
    float getRadioRSSI() override;
    float getRadioInstantRSSI() override;
    float getRadioSNR() override;
    int configureLoraRadio(float freq_mhz, float bw_khz, uint8_t sf,
                           uint8_t cr_denom, int8_t tx_power,
                           uint16_t preamble_len, uint8_t sync_word,
                           uint8_t crc_len) override;

    bool initGPS() override;
    void setGPSReceiverInitConfig(const gps::GpsReceiverInitConfig& config) override;
    gps::GpsReceiverProtocol getGPSReceiverProtocol() const override;
    void setGPSOnline(bool online) override;
    void deinitGPS() override;
    GPS& getGPS() override;
    bool isGPSReady() const override;
    void powerControl(PowerCtrlChannel_t channel, bool enable) override;
    bool syncTimeFromGPS(uint32_t gps_task_interval_ms = 0) override;

  private:
    HeltecV4R8Board();
    void setFrontEndReceive();
    void setFrontEndTransmit();
    void setFrontEndShutdown();

    uint32_t devices_probe_ = 0;
    uint8_t brightness_ = 8;
    uint8_t rotation_ = 0;
    bool display_ready_ = false;
    bool radio_ready_ = false;
    bool gps_ready_ = false;
    bool touch_ready_ = false;
    bool buzzer_ready_ = false;
    uint8_t message_tone_volume_ = 45;
    bool power_button_candidate_pressed_ = false;
    bool power_button_stable_pressed_ = false;
    uint32_t power_button_candidate_since_ms_ = 0;
    gps::GpsReceiverInitConfig gps_init_config_{};
    gps::GpsReceiverProtocol gps_receiver_protocol_ = gps::GpsReceiverProtocol::Unknown;
    GPS gps_{};
    SPIClass& radio_spi_ = SPI;
    Module lora_module_{LORA_CS, LORA_IRQ, LORA_RST, LORA_BUSY, radio_spi_};
    SX1262 radio_{&lora_module_};
    bool sd_ready_ = false;
};

} // namespace boards::heltec_v4_r8

extern BoardBase& board;
