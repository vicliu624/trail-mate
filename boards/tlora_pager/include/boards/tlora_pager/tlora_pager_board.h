/**
 * @file TLoRaPagerBoard.h
 * @brief T-LoRa-Pager board hardware abstraction layer
 *
 * This class provides a unified interface to all hardware components on the
 * LilyGo T-LoRa-Pager board, including display, GPS, LoRa, sensors, etc.
 */

#pragma once

#include <AW9364LedDriver.hpp>
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <memory>

#include "board/BoardBase.h"
#include "board/GpsBoard.h"
#include "board/LoraBoard.h"
#include "board/MotionBoard.h"
#include "board/SdBoard.h"

// Forward declaration to avoid circular includes
namespace app
{
class AppContext;
}

// Power management and battery
#define XPOWERS_CHIP_BQ25896
#include <GaugeBQ27220.hpp>
#include <XPowersLib.h>

// Sensors and peripherals
#include <ExtensionIOXL9555.hpp>
#include <RadioLib.h>
#include <SensorBHI260AP.hpp>
#include <SensorDRV2605.hpp>
#include <SensorPCF85063.hpp>

// Audio codec
#include "audio/codec/esp_codec.h"

// Keyboard
#ifdef USING_INPUT_DEV_KEYBOARD
#include "board/LilyGoKeyboard.h"
#endif

#include "board/TLoRaPagerTypes.h"
#include "display/BrightnessController.h"
#include "display/DisplayInterface.h"
#include "input/rotary/Rotary.h"
#include "pins_arduino.h"
#include "platform/esp/arduino_common/gps/GPS.h"
#include "power/battery_estimator.h"

#if defined(ARDUINO_LILYGO_LORA_SX1262)
class SX1262Access : public SX1262
{
  public:
    using SX1262::SX1262;
    using SX126x::readRegister;
    using SX126x::setTxParams;
    using SX126x::writeRegister;
};
#endif

#define newModule() new Module(LORA_CS, LORA_IRQ, LORA_RST, LORA_BUSY)

namespace boards::tlora_pager
{

enum class PagerAudioOwner : uint8_t
{
    None,
    MessageTone,
    IncomingCallTone,
    ReticulumCall,
    VoiceMessage,
    Walkie,
    Sstv,
    Music,
};

/**
 * @class TLoRaPagerBoard
 * @brief Main board class for T-LoRa-Pager hardware
 *
 * This class manages all hardware components on the T-LoRa-Pager board.
 * It provides initialization, control, and status query functions for each component.
 */
class TLoRaPagerBoard : public BoardBase,
                        public LoraBoard,
                        public GpsBoard,
                        public MotionBoard,
                        public SdBoard,
                        public LilyGo_Display,
                        public LilyGoDispArduinoSPI,
                        public BrightnessController<TLoRaPagerBoard, 0, 16, 50>
{
  public:
    /**
     * @brief Get the singleton instance of TLoRaPagerBoard
     * @return Pointer to the singleton instance
     */
    static TLoRaPagerBoard* getInstance();

    /**
     * @brief Initialize the board and all hardware components
     * @param disable_hw_init Bitmask to disable specific hardware initialization
     *                        Use NO_HW_* flags from TLoRaPagerTypes.h
     * @return Bitmask indicating which hardware components are online (HW_* flags)
     */
    uint32_t begin(uint32_t disable_hw_init = 0) override;
    // Boot is deliberately split: display hardware becomes visible before
    // radio, storage, audio, and background input services are started.
    uint32_t beginDisplayHardware(uint32_t disable_hw_init = 0);
    uint32_t beginServices(uint32_t disable_hw_init = 0);

    /**
     * @brief Main loop function - call this periodically in your main loop
     *
     * This function processes board background tasks.
     */
    void loop();

    // Hardware initialization functions
    bool initPMU();
    bool initGPS() override;
    void deinitGPS() override;
    bool initLoRa();
    bool initKeyboard();
    bool initDrv();
    bool initSensor();
    bool initRTC();
    bool installSD();
    bool ensureSDReady() override;
    void uninstallSD();
    bool isCardReady() override;

    /**
     * @brief Sync RTC time from GPS (if GPS time is valid)
     * @param gps_task_interval_ms Optional: GPS task interval in milliseconds (for delay compensation)
     * @return true if time was synced successfully, false otherwise
     *
     * This function checks if GPS date and time are valid, and if RTC is ready.
     * If both conditions are met, it sets the RTC time from GPS with delay compensation.
     * Can be called from GPS task or from UI (e.g., clock settings page).
     *
     * Delay compensation accounts for:
     * - GPS NMEA message age (typically 0.5-2 seconds)
     * - GPS task interval (if provided, for better accuracy)
     * - Processing and RTC write delays
     */
    bool syncTimeFromGPS(uint32_t gps_task_interval_ms = 0) override;

    /**
     * @brief Update GPS online flag
     * @param online true to set HW_GPS_ONLINE, false to clear it
     */
    void setGPSOnlineInternal(bool online)
    {
        if (online)
        {
            devices_probe |= HW_GPS_ONLINE;
        }
        else
        {
            devices_probe &= ~HW_GPS_ONLINE;
        }
    }

    // Power control
    void powerControl(PowerCtrlChannel_t ch, bool enable) override;

    // BOOT button management. The physical POWER key is connected to the
    // BQ25896/QON power path and is not a runtime ESP GPIO.
    /**
     * @brief Initialize BOOT button handling
     * @return true if initialization successful, false otherwise
     */
    bool initPowerButton();

    /**
     * @brief Handle BOOT button press (call this in main loop)
     * Processes BOOT button events for wake/shutdown functionality
     */
    void handlePowerButton() override;

    /**
     * @brief Shutdown the device safely
     * @param save_data If true, save application data before shutdown
     */
    void shutdown(bool save_data = true);

    /**
     * @brief Software-initiated shutdown (for UI buttons, etc.)
     * Checks shutdown conditions before requesting BQ25896 Power OFF
     */
    void softwareShutdown() override;

    /**
     * @brief Wake up the device from sleep
     */
    void wakeUp() override;

    /** @brief Turn off screen-owned peripheral power when screen sleeps to save power */
    void enterScreenSleep() override;
    /** @brief Restore screen-owned peripheral power when screen wakes */
    void exitScreenSleep() override;

    void setPowerTier(int tier) override;
    int getPowerTier() const override
    {
        return power_tier_;
    }

    // Display
    void setBrightness(uint8_t level) override;
    uint8_t getBrightness() override;
    void setRotation(uint8_t rotation) override;
    uint8_t getRotation() override;
    uint16_t width() override;
    uint16_t height() override;
    void pushColors(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t* color) override;
    DisplayTransferResult transferPixels(uint16_t x1,
                                         uint16_t y1,
                                         uint16_t x2,
                                         uint16_t y2,
                                         uint16_t* color) override;
    bool pushColorsResult(uint16_t x1,
                          uint16_t y1,
                          uint16_t x2,
                          uint16_t y2,
                          uint16_t* color) override;

    // Rotary encoder
    bool hasEncoder() override;
    RotaryMsg_t getRotary() override;
    void feedback(void* args = NULL) override;

    // Touch (not available on T-LoRa-Pager)
    bool hasTouch() override { return false; }

    // Haptic feedback
    /**
     * @brief Trigger haptic feedback (vibration)
     */
    void vibrator() override;

    /**
     * @brief Stop haptic feedback
     */
    void stopVibrator() override;

    /**
     * @brief Play incoming-message prompt tone
     */
    void playMessageTone() override;
    void playIncomingCallTone(const volatile bool* stop_requested = nullptr);
    void setMessageToneVolume(uint8_t volume_percent) override;
    uint8_t getMessageToneVolume() const override;

    int openAudioSession(PagerAudioOwner owner, uint8_t bits_per_sample,
                         uint8_t channels, uint32_t sample_rate,
                         bool speaker_enabled);
    void closeAudioSession(PagerAudioOwner owner);
    int audioRead(PagerAudioOwner owner, uint8_t* buffer, size_t size);
    int audioWrite(PagerAudioOwner owner, const uint8_t* buffer, size_t size);
    bool audioSetVolume(PagerAudioOwner owner, uint8_t level);
    bool audioSetGain(PagerAudioOwner owner, float db_value);
    bool audioSetMute(PagerAudioOwner owner, bool enabled);
    bool audioSetOutMute(PagerAudioOwner owner, bool enabled);

    /**
     * @brief Set haptic effect waveform
     * @param effects Effect number (0-127, see DRV2605 documentation)
     */
    void setHapticEffects(uint8_t effects);

    /**
     * @brief Get current haptic effect
     * @return Effect number (0-127)
     */
    uint8_t getHapticEffects();

    // Keyboard
    bool hasKeyboard() override;
    void keyboardSetBrightness(uint8_t level) override;
    uint8_t keyboardGetBrightness() override;
    int getKey(char* c);
    int getKeyChar(char* c) override;

    // Hardware status queries
    /**
     * @brief Get hardware detection status bitmask
     * @return Bitmask with HW_* flags indicating which devices are online
     */
    uint32_t getDevicesProbe() const { return devices_probe; }

    /**
     * @brief Check if a specific hardware component is online
     * @param flag Hardware flag (e.g., HW_GPS_ONLINE, HW_LORA_ONLINE)
     * @return true if the hardware is online, false otherwise
     */
    bool isHardwareOnline(uint32_t flag) const { return (devices_probe & flag) != 0; }

    /**
     * @brief Check if GPS is initialized and online
     */
    bool isGPSReady() const override { return isHardwareOnline(HW_GPS_ONLINE); }
    bool hasGPSHardware() const override { return true; }
    bool hasSstvAudioInput() const override
    {
        return isHardwareOnline(HW_CODEC_ONLINE);
    }

    /**
     * @brief Check if LoRa is initialized and online
     */
    bool isRadioOnline() const override { return isHardwareOnline(HW_RADIO_ONLINE); }
    int transmitRadio(const uint8_t* data, size_t len) override;
    int startRadioReceive() override;
    uint32_t getRadioIrqFlags() override;
    int getRadioPacketLength(bool update) override;
    int readRadioData(uint8_t* buf, size_t len) override;
    void clearRadioIrqFlags(uint32_t flags) override;
    float getRadioRSSI() override;
    float getRadioInstantRSSI() override;
    float getRadioSNR() override;
    int configureLoraRadio(float freq_mhz, float bw_khz, uint8_t sf, uint8_t cr_denom,
                           int8_t tx_power, uint16_t preamble_len, uint8_t sync_word,
                           uint8_t crc_len) override;
    bool quiesceForExternalStorage() override;
    int radioStandby();
    int configureFskRadio(float freq_mhz, float bit_rate_kbps, float freq_dev_khz, float rx_bw_khz,
                          int8_t tx_power, uint16_t preamble_len, float tcxo_voltage,
                          const uint8_t* sync_word, size_t sync_word_len, uint8_t crc_len);
    int restoreLoRaRadio();
    int startRadioTransmit(const uint8_t* data, size_t len);
    int finishRadioTransmit();

    // GpsBoard
    void setGPSOnline(bool online) override { setGPSOnlineInternal(online); }
    GPS& getGPS() override { return gps; }

    // MotionBoard
    SensorBHI260AP& getMotionSensor() override { return sensor; }
    bool isSensorReady() const override { return isHardwareOnline(HW_BHI260AP_ONLINE); }

    /**
     * @brief Check if SD card is ready
     */
    bool isSDReady() const override { return isHardwareOnline(HW_SD_ONLINE); }

    /**
     * @brief Check if RTC is initialized and online
     */
    bool isRTCReady() const override { return isHardwareOnline(HW_RTC_ONLINE); }

    /**
     * @brief Get current time string from RTC
     * @param buffer Buffer to store the time string
     * @param buffer_size Size of the buffer (should be at least 16 bytes)
     * @param show_seconds If true, format as HH:MM:SS, else HH:MM (more efficient)
     * @return true if time was retrieved successfully, false otherwise
     */
    bool getRTCTimeString(char* buffer, size_t buffer_size, bool show_seconds = true);

    /**
     * @brief Adjust RTC time by offset minutes (e.g., timezone change)
     * @param offset_minutes Minutes to add (negative to subtract)
     * @return true if RTC updated successfully
     */
    bool adjustRTCByOffsetMinutes(int offset_minutes);

    /**
     * @brief Check if haptic driver is initialized and online
     */
    bool isHapticReady() const { return isHardwareOnline(HW_DRV_ONLINE); }

    /**
     * @brief Check if PMU is initialized and online
     */
    bool isPMUReady() const { return isHardwareOnline(HW_PMU_ONLINE); }

    /**
     * @brief Best-effort USB VBUS voltage in millivolts (0 if unavailable)
     *
     * Uses PMU ADC when online and VBUS is present; intended for UI/diagnostic display only, not safety-critical.
     */
    int getUsbVoltageMv_bestEffort() const;

    /**
     * @brief Best-effort battery charge current in milliamps (0 if not charging)
     *
     * Relies on PMU ADC and charge-status registers; intended for UI display only.
     */
    int getChargeCurrentMa_bestEffort() const;

    /**
     * @brief Re-apply BQ27220 capacity profile from NVS preferences.
     *
     * Reads gauge_design_mah / gauge_full_mah from NVS space \"power\" (if present),
     * and updates the BQ27220 profile via gauge.setNewCapacity(...). Used to apply
     * Settings changes at runtime without reboot.
     */
    void reloadGaugeCapacityFromPrefs();

    /**
     * @brief Check if battery gauge is initialized and online
     */
    bool isGaugeReady() const { return isHardwareOnline(HW_GAUGE_ONLINE); }

    /**
     * @brief Last valid battery temperature in degrees Celsius (NAN if unavailable)
     */
    float getBatteryTemperatureC_bestEffort() const;

    /**
     * @brief Get battery level percentage (0-100)
     * @return Battery percentage, or -1 if gauge is not ready
     */
    int getBatteryLevel() override;

    /**
     * @brief Check if battery is currently charging
     * @return true if charging, false if not charging or PMU is not ready
     */
    bool isCharging() override;

    /**
     * @brief Read ADC value with optimal accuracy and minimal resource usage
     * @param pin GPIO pin number (must be ADC-capable)
     * @param samples Number of samples to average (default: 8, range: 1-64)
     *                 More samples = more accurate but slower. 8 is usually optimal.
     * @return ADC value (0-4095 for 12-bit), or -1 if pin is invalid
     *
     * This function uses multiple sampling and averaging to reduce noise,
     * while keeping resource usage minimal by using a small sample count.
     * For best accuracy with minimal overhead, use 8 samples (default).
     */
    int readADC(uint8_t pin, uint8_t samples = 8);

    /**
     * @brief Read ADC voltage in millivolts
     * @param pin GPIO pin number (must be ADC-capable)
     * @param samples Number of samples to average (default: 8)
     * @param attenuation ADC attenuation (0-3, default: 3 for 11dB = 0-3.3V range)
     *                    0 = 0dB (0-1.1V), 1 = 2.5dB (0-1.5V), 2 = 6dB (0-2.2V), 3 = 11dB (0-3.3V)
     * @return Voltage in millivolts, or -1 if pin is invalid
     *
     * This function reads ADC and converts to voltage.
     * Default attenuation (3 = 11dB) allows 0-3.3V range.
     */
    int readADCVoltage(uint8_t pin, uint8_t samples = 8, uint8_t attenuation = 3);

    // Public hardware instances
    GPS gps;
    SensorBHI260AP sensor;
    SensorPCF85063 rtc;
    SensorDRV2605 drv;
    GaugeBQ27220 gauge;
    AW9364LedDriver backlight;
    PowersBQ25896 pmu;
    Rotary rotary = Rotary(ROTARY_A, ROTARY_B);
    ExtensionIOXL9555 io;

#ifdef USING_INPUT_DEV_KEYBOARD
    LilyGoKeyboard kb;
#endif

#ifdef USING_AUDIO_CODEC
    EspCodec codec;
#endif

#if defined(ARDUINO_LILYGO_LORA_SX1262)
    SX1262Access radio_ = newModule();
#elif defined(ARDUINO_LILYGO_LORA_CC1101)
    CC1101 radio_ = newModule();
#elif defined(ARDUINO_LILYGO_LORA_LR1121)
    LR1121 radio_ = newModule();
#elif defined(ARDUINO_LILYGO_LORA_SI4432)
    Si4432 radio_ = newModule();
#endif

  private:
    bool display_hardware_initialized_ = false;
    bool display_only_boot_ = false;
    bool services_initialized_ = false;
    struct CachedLoRaConfig
    {
        bool valid = false;
        float freq_mhz = 0.0f;
        float bw_khz = 0.0f;
        uint8_t sf = 0;
        uint8_t cr_denom = 0;
        int8_t tx_power = 0;
        uint16_t preamble_len = 0;
        uint8_t sync_word = 0;
        uint8_t crc_len = 0;
    };

    // Singleton pattern - prevent copy and assignment
    TLoRaPagerBoard();
    ~TLoRaPagerBoard();
    TLoRaPagerBoard(const TLoRaPagerBoard&) = delete;
    TLoRaPagerBoard& operator=(const TLoRaPagerBoard&) = delete;

    /**
     * @brief Initialize shared SPI bus CS pins
     */
    void initShareSPIPins();

    /**
     * @brief Rotary encoder task (FreeRTOS task)
     * @param p Task parameter (unused)
     */
    static void rotaryTask(void* p);

  private:
    enum class ShutdownMode : uint8_t
    {
        DeepSleep,
        PowerOff,
    };

    // Two-stage power-off implementation
    bool isUsbPresent_bestEffort();
    void shutdownImpl(bool save_data, ShutdownMode mode);

    CachedLoRaConfig lora_config_;
    power::BatteryEstimator battery_estimator_{};
    int power_tier_ = 0;          ///< 0=Normal, 1=Low(<=20%), 2=Critical(<=10%)
    uint32_t devices_probe = 0;   ///< Hardware detection status bitmask
    uint8_t _haptic_effects = 15; ///< Default haptic effect (strong buzz for message notification)
    uint8_t _message_tone_volume = 45;
};

extern TLoRaPagerBoard& instance;
extern BoardBase& board;

void persistObservedUtc(TLoRaPagerBoard& target);

} // namespace boards::tlora_pager

#define DEVICE_MAX_BRIGHTNESS_LEVEL 16
#define DEVICE_MIN_BRIGHTNESS_LEVEL 2
