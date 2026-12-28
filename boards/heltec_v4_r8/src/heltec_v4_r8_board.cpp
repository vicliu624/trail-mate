/**
 * @file    heltec_v4_r8_board.cpp
 * @brief   Heltec V4 R8 TFT board runtime.
 * @author  TrailMate
 * @version 1.0
 * @date    2026-12-08
 * @note    Owns the board-specific display, SX1262/FEM, and GNSS setup.
 */

#include "boards/heltec_v4_r8/heltec_v4_r8_board.h"

#include "display/drivers/ST7789TDeck.h"
#include "platform/esp/boards/board_runtime.h"
#include "platform/esp/arduino_common/power/battery_adc.h"
#include "platform/esp/arduino_common/storage/sd_card_runtime.h"
#include "platform/esp/common/shared_spi_coordinator.h"
#include "platform/radio/radio_power.h"
#include "platform/ui/screen_runtime.h"
#include "power/battery_estimator.h"
#include "sys/clock.h"
#include "sys/epoch_observation.h"
#include "sys/gnss_epoch.h"
#include <cmath>
#include <ctime>
#include <esp_sleep.h>
#include <sys/time.h>
#include <Wire.h>

namespace boards::heltec_v4_r8
{
namespace
{
constexpr float kRadioMinFrequencyMHz = 860.0F;
constexpr float kRadioMaxFrequencyMHz = 930.0F;
constexpr int8_t kKct8103MinDriveDbm = -9;
constexpr int8_t kKct8103MaxDriveDbm = 10;
constexpr uint32_t kRadioTxTimeoutMaxMs = 120000U;
constexpr uint32_t kDisplaySpiHz = 40000000U;
constexpr uint32_t kSharedSpiSdHz = 10000000U;
constexpr uint32_t kSharedSpiBusOwnerId = 0x56345238U;
constexpr uint32_t kSharedSpiRadioWaitMs = 250U;
constexpr uint32_t kTouchI2cFrequencyHz = 400000U;
constexpr uint32_t kPowerButtonDebounceMs = 30U;
constexpr uint8_t kTouchI2cAddress = 0x2EU;
constexpr uint8_t kTouchFrameSize = 16U;
constexpr uint8_t kBuzzerLedcChannel = 0U;
constexpr uint8_t kBuzzerLedcResolution = 10U;
constexpr uint16_t kBuzzerInitialFrequencyHz = 1000U;
constexpr const char* kSharedSpiBusOwner = "heltec_v4_r8_radio";
constexpr uint8_t kGpsProfileAuto = 0;
constexpr uint8_t kGpsProfileNmeaPassive = 1;
constexpr uint8_t kGpsProfileUbxLegacy = 2;
constexpr uint8_t kGpsProfileUbxModern = 3;

SPIClass s_display_sd_spi(HSPI);

/**
 * @brief       Read one CHSC6X frame using I2C polling.
 * @param[out]  frame  Destination for the controller frame.
 * @return      True when a complete frame was read.
 */
bool readTouchFrame(uint8_t* frame)
{
    if (frame == nullptr)
    {
        return false;
    }

    Wire.beginTransmission(kTouchI2cAddress);
    if (Wire.write(0x00U) != 1U)
    {
        (void)Wire.endTransmission();
        return false;
    }
    if (Wire.endTransmission(false) != 0)
    {
        return false;
    }

    const size_t received = Wire.requestFrom(
        kTouchI2cAddress, kTouchFrameSize, static_cast<uint8_t>(true));
    if (received != kTouchFrameSize)
    {
        while (Wire.available() > 0)
        {
            (void)Wire.read();
        }
        return false;
    }

    for (uint8_t index = 0; index < kTouchFrameSize; ++index)
    {
        if (Wire.available() <= 0)
        {
            return false;
        }
        frame[index] = static_cast<uint8_t>(Wire.read());
    }
    return true;
}

/**
 * @brief       Scale a calibrated touch coordinate to a display axis.
 * @param[in]   value  Raw coordinate.
 * @param[in]   lower  First calibrated raw coordinate.
 * @param[in]   upper  Last calibrated raw coordinate.
 * @param[in]   out_max  Last display coordinate.
 * @return      Bounded display coordinate.
 */
uint16_t scaleTouchAxis(uint16_t value, uint16_t lower, uint16_t upper,
                        uint16_t out_max)
{
    if (upper <= lower || value <= lower)
    {
        return 0;
    }
    if (value >= upper)
    {
        return out_max;
    }

    const uint32_t numerator =
        static_cast<uint32_t>(value - lower) * out_max;
    const uint32_t denominator = static_cast<uint32_t>(upper - lower);
    return static_cast<uint16_t>(
        (numerator + denominator / 2U) / denominator);
}

const CommandTable_t kHeltecV4R8DisplayInit[] = {
    {0x10, {0}, 0xA0},
    {0x01, {0}, 0xC0},
    {0x11, {0}, 0xE0},
    {0x13, {0}, 0},
    {0x36, {0x00}, 1},
    {0x3A, {0x55}, 1},
    {0xB7, {0x44}, 1},
    {0xBB, {0x24}, 1},
    {0xC3, {0x13}, 1},
    {0xD0, {0xA4, 0xA1}, 2},
    {0xB0, {0x00, 0xC0}, 2},
    {0xE0, {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44,
            0x42, 0x06, 0x0E, 0x12, 0x14, 0x17}, 14},
    {0xE1, {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54,
            0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E}, 14},
    {0x26, {0x01}, 1},
    {0x21, {0}, 0},
    {0x29, {0}, 0x80},
};

/**
 * @brief       Check that the configured GNSS baud rate is within the UART range.
 * @param[in]   baud  Requested receiver baud rate.
 * @return      True when the value can be used by the UART driver.
 */
bool isSupportedGpsBaud(uint32_t baud)
{
    return baud >= 4800U && baud <= 115200U;
}

class RadioGuard
{
  public:
    explicit RadioGuard(SPIClass& spi)
        : spi_(&spi), bus_token_(
                           ::platform::esp::common::shared_spi_coordinator(),
                           makeRequest())
    {
        if (bus_token_.acquired())
        {
            spi_->begin(LORA_SCK, LORA_MISO, LORA_MOSI);
        }
    }

    bool locked() const
    {
        return bus_token_.acquired();
    }

  private:
    static sys::runtime::BusAcquireRequest makeRequest()
    {
        sys::runtime::BusAcquireRequest request{};
        request.resource =
            ::platform::esp::common::SharedSpiCoordinator::kSharedBusResource;
        request.policy = sys::runtime::BusAccessPolicy::InteractiveWorkerBounded;
        request.command_id = kSharedSpiBusOwnerId + 1U;
        request.origin = kSharedSpiBusOwnerId;
        request.deadline_ms = sys::millis_now() + kSharedSpiRadioWaitMs;
        request.owner_label = kSharedSpiBusOwner;
        return request;
    }

    SPIClass* spi_;
    sys::runtime::ScopedBusAccessToken bus_token_;
};

/**
 * @brief       Convert requested antenna power to SX1262 input drive.
 * @param[in]   requested_dbm  Requested output power before regional policy.
 * @return      SX1262 drive power bounded by the FEM input range.
 */
int8_t kct8103DrivePower(int8_t requested_dbm)
{
    const int16_t drive = static_cast<int16_t>(requested_dbm) - 31;
    if (drive < kKct8103MinDriveDbm)
    {
        return kKct8103MinDriveDbm;
    }
    if (drive > kKct8103MaxDriveDbm)
    {
        return kKct8103MaxDriveDbm;
    }
    return static_cast<int8_t>(drive);
}
} // namespace

HeltecV4R8Board::HeltecV4R8Board()
    : LilyGo_Display(SPI_DRIVER, false),
      LilyGoDispArduinoSPI(SCREEN_WIDTH, SCREEN_HEIGHT,
                           kHeltecV4R8DisplayInit,
                           sizeof(kHeltecV4R8DisplayInit) /
                               sizeof(kHeltecV4R8DisplayInit[0]),
                           display::drivers::ST7789TDeck::getRotationConfig(
                               SCREEN_WIDTH, SCREEN_HEIGHT),
                           display::drivers::ST7789TDeck::getTransferConfig())
{
}

HeltecV4R8Board& HeltecV4R8Board::instance()
{
    static HeltecV4R8Board board_instance;
    return board_instance;
}

uint32_t HeltecV4R8Board::begin(uint32_t disable_hw_init)
{
    (void)disable_hw_init;
    Serial.begin(115200);

    pinMode(POWER_BUTTON_PIN, INPUT_PULLUP);
    power_button_candidate_pressed_ =
        digitalRead(POWER_BUTTON_PIN) == POWER_BUTTON_ACTIVE;
    power_button_stable_pressed_ = power_button_candidate_pressed_;
    power_button_candidate_since_ms_ = millis();

    pinMode(PIN_VEXT_EN, OUTPUT);
    digitalWrite(PIN_VEXT_EN, !PIN_VEXT_EN_ACTIVE);
    delay(10);
    digitalWrite(PIN_VEXT_EN, PIN_VEXT_EN_ACTIVE);
    delay(10);
    Serial.printf("[BOARD][POWER] vext pin=%d active=%d gpio=%d\n",
                  PIN_VEXT_EN,
                  PIN_VEXT_EN_ACTIVE,
                  digitalRead(PIN_VEXT_EN));

    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);
    buzzer_ready_ = ledcSetup(kBuzzerLedcChannel,
                              kBuzzerInitialFrequencyHz,
                              kBuzzerLedcResolution) > 0.0;
    if (buzzer_ready_)
    {
        ledcAttachPin(PIN_BUZZER, kBuzzerLedcChannel);
        ledcWrite(kBuzzerLedcChannel, 0U);
    }

    pinMode(GPS_POWER_EN, OUTPUT);
    digitalWrite(GPS_POWER_EN, HIGH);
    pinMode(PA_CSD, OUTPUT);
    pinMode(PA_CTX, OUTPUT);
    pinMode(VFEM_CTRL, OUTPUT);
    setFrontEndShutdown();

    pinMode(DISP_CS, OUTPUT);
    digitalWrite(DISP_CS, HIGH);
    pinMode(LORA_CS, OUTPUT);
    digitalWrite(LORA_CS, HIGH);

    display_ready_ = LilyGoDispArduinoSPI::init(
        DISP_SCK, DISP_MISO, DISP_MOSI, DISP_CS, DISP_RST, DISP_DC,
        DISP_BL, 40, s_display_sd_spi);
    if (display_ready_)
    {
        s_display_sd_spi.setFrequency(kDisplaySpiHz);
        Serial.printf("[DISPLAY][SPI] host=HSPI hz=%lu shared_sd_cs=%d\n",
                      static_cast<unsigned long>(kDisplaySpiHz), SD_CS);
        LilyGoDispArduinoSPI::setRotation(0);
        rotation_ = LilyGoDispArduinoSPI::getRotation();
        setBrightness(brightness_);
    }

    const bool touch_bus_ready =
        Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, kTouchI2cFrequencyHz);
    bool touch_device_ack = false;
    if (touch_bus_ready)
    {
        delay(60);
        Wire.beginTransmission(kTouchI2cAddress);
        touch_device_ack = Wire.endTransmission() == 0;
        touch_ready_ = touch_device_ack;
    }
    radio_spi_.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_CS);
    int radio_rc = RADIOLIB_ERR_UNKNOWN;
    {
        RadioGuard guard(radio_spi_);
        Serial.printf(
            "[RADIO][INIT] spi_host=VSPI sck=%d miso=%d mosi=%d cs=%d "
            "rst=%d busy=%d dio1=%d guard=%d\n",
            LORA_SCK,
            LORA_MISO,
            LORA_MOSI,
            LORA_CS,
            LORA_RST,
            LORA_BUSY,
            LORA_IRQ,
            guard.locked() ? 1 : 0);
        if (!guard.locked())
        {
            Serial.println("[RADIO][INIT] failed reason=spi_lock");
            setFrontEndShutdown();
        }
        else
        {
            radio_rc = radio_.begin(868.0F, 125.0F, 9, 7,
                                    RADIOLIB_SX126X_SYNC_WORD_PRIVATE,
                                    10, 8, 1.8F, false);
            Serial.printf("[RADIO][INIT] radiolib_begin_rc=%d\n", radio_rc);
            if (radio_rc == RADIOLIB_ERR_NONE)
            {
                const int16_t rf_switch_rc = radio_.setDio2AsRfSwitch(true);
                Serial.printf("[RADIO][INIT] dio2_rf_switch=true rc=%d\n",
                              rf_switch_rc);
                if (rf_switch_rc == RADIOLIB_ERR_NONE)
                {
                    radio_ready_ = true;
                    devices_probe_ |= HW_RADIO_ONLINE;
                    setFrontEndReceive();
                }
                else
                {
                    setFrontEndShutdown();
                }
            }
            else
            {
                setFrontEndShutdown();
            }
        }
    }
    Serial.printf("[RADIO][INIT] ready=%d probe=0x%08lX\n",
                  radio_ready_ ? 1 : 0,
                  static_cast<unsigned long>(devices_probe_));

    return devices_probe_;
}

void HeltecV4R8Board::wakeUp()
{
    setFrontEndShutdown();
    if (radio_ready_)
    {
        (void)startRadioReceive();
    }
}

void HeltecV4R8Board::handlePowerButton()
{
    const uint32_t now_ms = millis();
    const bool pressed = digitalRead(POWER_BUTTON_PIN) == POWER_BUTTON_ACTIVE;
    if (pressed != power_button_candidate_pressed_)
    {
        power_button_candidate_pressed_ = pressed;
        power_button_candidate_since_ms_ = now_ms;
        return;
    }

    if (pressed == power_button_stable_pressed_ ||
        static_cast<uint32_t>(now_ms - power_button_candidate_since_ms_) <
            kPowerButtonDebounceMs)
    {
        return;
    }

    power_button_stable_pressed_ = pressed;
    if (!pressed)
    {
        return;
    }

    if (::platform::ui::screen::is_sleeping() ||
        ::platform::ui::screen::is_saver_active())
    {
        Serial.println("[ScreenPower][BUTTON] resume request");
        ::platform::ui::screen::request_resume();
    }
    else
    {
        ::platform::ui::screen::record_activity();
    }
}

void HeltecV4R8Board::softwareShutdown()
{
    setFrontEndShutdown();
    if (gps_ready_)
    {
        Serial1.end();
        digitalWrite(GPS_POWER_EN, HIGH);
        setGPSOnline(false);
    }

    if (sd_ready_)
    {
        uninstallSD();
    }

    setBrightness(0);
    pinMode(POWER_BUTTON_PIN, INPUT_PULLUP);
    (void)esp_sleep_enable_ext0_wakeup(
        static_cast<gpio_num_t>(POWER_BUTTON_PIN), 0);
    esp_deep_sleep_start();
}

void HeltecV4R8Board::setBrightness(uint8_t level)
{
    brightness_ = level;
    if (!display_ready_)
    {
        return;
    }
    LilyGoDispArduinoSPI::setBrightness(level);
}

uint8_t HeltecV4R8Board::getBrightness()
{
    return brightness_;
}

bool HeltecV4R8Board::hasKeyboard()
{
    return false;
}

bool HeltecV4R8Board::hasTouch()
{
    return touch_ready_;
}

uint8_t HeltecV4R8Board::getPoint(int16_t* x, int16_t* y, uint8_t count)
{
    if (!touch_ready_ || x == nullptr || y == nullptr || count == 0U)
    {
        return 0;
    }

    uint8_t frame[kTouchFrameSize] = {};
    if (!readTouchFrame(frame))
    {
        return 0;
    }

    const bool all_zero = frame[2] == 0U && frame[3] == 0U &&
                          frame[4] == 0U && frame[6] == 0U;
    const bool all_high = frame[2] == 0xFFU && frame[3] == 0xFFU &&
                          frame[4] == 0xFFU && frame[6] == 0xFFU;
    if (all_zero || all_high || (frame[2] & 0x07U) == 0U ||
        (frame[3] & 0xC0U) == 0xC0U)
    {
        return 0;
    }

    const uint16_t raw_x = static_cast<uint16_t>(
        (static_cast<uint16_t>(frame[3] & 0x0FU) << 8U) | frame[4]);
    const uint16_t raw_y = static_cast<uint16_t>(
        (static_cast<uint16_t>(frame[5] & 0x0FU) << 8U) | frame[6]);
    // Reject invalid samples before calibration can turn them into edge taps.
    if (raw_x >= SCREEN_WIDTH || raw_y >= SCREEN_HEIGHT)
    {
        return 0;
    }

    const uint16_t mapped_x = scaleTouchAxis(raw_x, 14U, 231U, 239U);
    const uint16_t mapped_y = raw_y;

    switch (rotation_ & 0x03U)
    {
    case 1U:
        *x = static_cast<int16_t>(319U - mapped_y);
        *y = static_cast<int16_t>(mapped_x);
        break;
    case 2U:
        *x = static_cast<int16_t>(239U - mapped_x);
        *y = static_cast<int16_t>(319U - mapped_y);
        break;
    case 3U:
        *x = static_cast<int16_t>(mapped_y);
        *y = static_cast<int16_t>(239U - mapped_x);
        break;
    default:
        *x = static_cast<int16_t>(mapped_x);
        *y = static_cast<int16_t>(mapped_y);
        break;
    }

    return 1;
}

void HeltecV4R8Board::keyboardSetBrightness(uint8_t level)
{
    (void)level;
}

uint8_t HeltecV4R8Board::keyboardGetBrightness()
{
    return 0;
}

bool HeltecV4R8Board::isRTCReady() const
{
    return time(nullptr) > 0;
}

bool HeltecV4R8Board::isCharging()
{
    return false;
}

int HeltecV4R8Board::getBatteryLevel()
{
    // Without a charge-state input, the estimator can suppress real voltage rises.
    const int battery_mv =
        ::platform::esp::arduino_common::power::read_battery_adc_millivolts(
            BOARD_BAT_ADC, 49U, 10U);
    return power::batteryPercentFromLipoMillivolts(battery_mv);
}

bool HeltecV4R8Board::isSDReady() const
{
    return sd_ready_;
}

bool HeltecV4R8Board::isCardReady()
{
    return ::platform::esp::arduino_common::storage::sd_card_ready();
}

bool HeltecV4R8Board::installSD()
{
    if (!::platform::esp::boards::storageStartupGateSatisfied())
    {
        Serial.println("[SD] mount deferred: first shared-SPI display transaction incomplete");
        return false;
    }

    const ::platform::esp::arduino_common::storage::SdSpiBusConfig spi_bus{
        s_display_sd_spi, DISP_SCK, DISP_MISO, DISP_MOSI};
    const bool mounted =
        ::platform::esp::arduino_common::storage::mount_sd_card(
            SD_CS, spi_bus, kSharedSpiSdHz, "/sd", 8);
    Serial.printf("[SD] shared HSPI mount cs=%d requested_hz=%lu result=%d\n",
                  SD_CS,
                  static_cast<unsigned long>(kSharedSpiSdHz),
                  mounted ? 1 : 0);
    return mounted;
}

bool HeltecV4R8Board::ensureSDReady()
{
    sd_ready_ = isCardReady() || installSD();
    if (sd_ready_)
    {
        devices_probe_ |= HW_SD_ONLINE;
    }
    else
    {
        devices_probe_ &= ~HW_SD_ONLINE;
    }
    return sd_ready_;
}

void HeltecV4R8Board::uninstallSD()
{
    ::platform::esp::arduino_common::storage::unmount_sd_card();
    sd_ready_ = false;
    devices_probe_ &= ~HW_SD_ONLINE;
}

bool HeltecV4R8Board::isGPSReady() const
{
    return gps_ready_;
}

bool HeltecV4R8Board::hasGPSHardware() const
{
    return true;
}

void HeltecV4R8Board::vibrator()
{
}

void HeltecV4R8Board::stopVibrator()
{
}

void HeltecV4R8Board::playMessageTone()
{
    if (!buzzer_ready_ || message_tone_volume_ == 0U)
    {
        return;
    }

    struct ToneStep
    {
        uint16_t frequency_hz;
        uint16_t duration_ms;
        uint16_t gap_ms;
    };

    static constexpr ToneStep kMessageTone[] = {
        {1760U, 90U, 45U},
        {2093U, 140U, 0U},
    };
    const uint32_t duty = (1023U * message_tone_volume_) / 200U;

    for (const ToneStep& step : kMessageTone)
    {
        (void)ledcWriteTone(kBuzzerLedcChannel, step.frequency_hz);
        ledcWrite(kBuzzerLedcChannel, duty);
        delay(step.duration_ms);
        ledcWrite(kBuzzerLedcChannel, 0U);
        if (step.gap_ms > 0U)
        {
            delay(step.gap_ms);
        }
    }

    digitalWrite(PIN_BUZZER, LOW);
}

void HeltecV4R8Board::setMessageToneVolume(uint8_t volume_percent)
{
    message_tone_volume_ = volume_percent > 100U ? 100U : volume_percent;
}

uint8_t HeltecV4R8Board::getMessageToneVolume() const
{
    return message_tone_volume_;
}

void HeltecV4R8Board::setRotation(uint8_t rotation)
{
    LilyGoDispArduinoSPI::setRotation(rotation);
    rotation_ = LilyGoDispArduinoSPI::getRotation();
}

uint8_t HeltecV4R8Board::getRotation()
{
    return rotation_;
}

void HeltecV4R8Board::pushColors(uint16_t x1, uint16_t y1, uint16_t x2,
                                 uint16_t y2, uint16_t* color)
{
    LilyGoDispArduinoSPI::pushColors(x1, y1, x2, y2, color);
}

DisplayTransferResult HeltecV4R8Board::transferPixels(
    uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t* color)
{
    return LilyGoDispArduinoSPI::transferPixels(x1, y1, x2, y2, color);
}

bool HeltecV4R8Board::pushColorsResult(uint16_t x1, uint16_t y1,
                                       uint16_t x2, uint16_t y2,
                                       uint16_t* color)
{
    return LilyGoDispArduinoSPI::pushColorsResult(x1, y1, x2, y2, color);
}

uint16_t HeltecV4R8Board::width()
{
    return LilyGoDispArduinoSPI::_width;
}

uint16_t HeltecV4R8Board::height()
{
    return LilyGoDispArduinoSPI::_height;
}

bool HeltecV4R8Board::useDMA()
{
    return false;
}

bool HeltecV4R8Board::isRadioOnline() const
{
    return radio_ready_;
}

int HeltecV4R8Board::transmitRadio(const uint8_t* data, size_t len)
{
    if (!radio_ready_ || !platform::radio::power_policy().enabled() ||
        data == nullptr || len == 0)
    {
        return RADIOLIB_ERR_SPI_WRITE_FAILED;
    }

    RadioGuard guard(radio_spi_);
    if (!guard.locked())
    {
        setFrontEndReceive();
        return RADIOLIB_ERR_SPI_WRITE_FAILED;
    }
    setFrontEndTransmit();
    const uint64_t airtime_us = static_cast<uint64_t>(radio_.getTimeOnAir(len));
    uint64_t timeout_ms = 10U + (airtime_us * 5U + 999U) / 1000U;
    if (timeout_ms < 100U)
    {
        timeout_ms = 100U;
    }
    if (timeout_ms > kRadioTxTimeoutMaxMs)
    {
        timeout_ms = kRadioTxTimeoutMaxMs;
    }

    int rc = radio_.startTransmit(data, len);
    if (rc == RADIOLIB_ERR_NONE)
    {
        const uint32_t started_ms = millis();
        while (digitalRead(LORA_IRQ) == LOW &&
               static_cast<uint32_t>(millis() - started_ms) < timeout_ms)
        {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (digitalRead(LORA_IRQ) == LOW)
        {
            (void)radio_.finishTransmit();
            rc = RADIOLIB_ERR_TX_TIMEOUT;
        }
        else
        {
            rc = radio_.finishTransmit();
        }
    }
    setFrontEndReceive();
    return rc;
}

int HeltecV4R8Board::startRadioReceive()
{
    if (!radio_ready_ || !platform::radio::power_policy().enabled())
    {
        return RADIOLIB_ERR_SPI_WRITE_FAILED;
    }
    RadioGuard guard(radio_spi_);
    if (!guard.locked())
    {
        return RADIOLIB_ERR_SPI_WRITE_FAILED;
    }
    setFrontEndReceive();
    return radio_.startReceive();
}

uint32_t HeltecV4R8Board::getRadioIrqFlags()
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? radio_.getIrqFlags() : 0;
}

int HeltecV4R8Board::getRadioPacketLength(bool update)
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? static_cast<int>(radio_.getPacketLength(update)) : 0;
}

int HeltecV4R8Board::readRadioData(uint8_t* buffer, size_t len)
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? radio_.readData(buffer, len) : RADIOLIB_ERR_SPI_WRITE_FAILED;
}

void HeltecV4R8Board::clearRadioIrqFlags(uint32_t flags)
{
    RadioGuard guard(radio_spi_);
    if (guard.locked())
    {
        radio_.clearIrqFlags(flags);
    }
}

float HeltecV4R8Board::getRadioRSSI()
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? radio_.getRSSI() : NAN;
}

float HeltecV4R8Board::getRadioInstantRSSI()
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? radio_.getRSSI(false) : NAN;
}

float HeltecV4R8Board::getRadioSNR()
{
    RadioGuard guard(radio_spi_);
    return guard.locked() ? radio_.getSNR() : NAN;
}

int HeltecV4R8Board::configureLoraRadio(float freq_mhz, float bw_khz,
                                        uint8_t sf, uint8_t cr_denom,
                                        int8_t tx_power, uint16_t preamble_len,
                                        uint8_t sync_word, uint8_t crc_len)
{
    if (freq_mhz < kRadioMinFrequencyMHz || freq_mhz > kRadioMaxFrequencyMHz)
    {
        return RADIOLIB_ERR_INVALID_FREQUENCY;
    }
    RadioGuard guard(radio_spi_);
    if (!guard.locked())
    {
        return RADIOLIB_ERR_SPI_WRITE_FAILED;
    }

    int rc = radio_.setFrequency(freq_mhz);
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setBandwidth(bw_khz);
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setSpreadingFactor(sf);
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setCodingRate(cr_denom);
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setOutputPower(kct8103DrivePower(tx_power));
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setPreambleLength(preamble_len);
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setSyncWord(sync_word);
    }
    if (rc == RADIOLIB_ERR_NONE)
    {
        rc = radio_.setCRC(crc_len);
    }
    return rc;
}

bool HeltecV4R8Board::initGPS()
{
    pinMode(GPS_POWER_EN, OUTPUT);
    digitalWrite(GPS_POWER_EN, LOW);
    if (GPS_RST >= 0)
    {
        pinMode(GPS_RST, OUTPUT);
        digitalWrite(GPS_RST, LOW);
        delay(20);
        digitalWrite(GPS_RST, HIGH);
        delay(20);
    }
    const uint32_t baud = isSupportedGpsBaud(gps_init_config_.baud)
                              ? gps_init_config_.baud
                              : 9600U;
    Serial1.begin(baud, SERIAL_8N1, GPS_RX, GPS_TX);
    delay(100);
    gps_.attach(&Serial1);
    if (gps_init_config_.profile == kGpsProfileAuto ||
        gps_init_config_.profile == kGpsProfileNmeaPassive)
    {
        gps_receiver_protocol_ = gps::GpsReceiverProtocol::Nmea;
    }
    else if (gps_init_config_.profile == kGpsProfileUbxLegacy ||
             gps_init_config_.profile == kGpsProfileUbxModern)
    {
        gps_receiver_protocol_ = gps::GpsReceiverProtocol::Ubx;
    }
    else
    {
        gps_receiver_protocol_ = gps::GpsReceiverProtocol::Unknown;
    }
    gps_ready_ = true;
    devices_probe_ |= HW_GPS_ONLINE;
    Serial.printf(
        "[V4R8][GPS] UART ready baud=%lu rx=%d tx=%d vgnss=%d level=LOW protocol=%s\n",
        static_cast<unsigned long>(baud),
        GPS_RX,
        GPS_TX,
        GPS_POWER_EN,
        gps::gpsReceiverProtocolName(gps_receiver_protocol_));
    return true;
}

void HeltecV4R8Board::setGPSReceiverInitConfig(
    const gps::GpsReceiverInitConfig& config)
{
    gps_init_config_ = config;
}

gps::GpsReceiverProtocol HeltecV4R8Board::getGPSReceiverProtocol() const
{
    return gps_receiver_protocol_;
}

void HeltecV4R8Board::setGPSOnline(bool online)
{
    gps_ready_ = online;
    if (online)
    {
        devices_probe_ |= HW_GPS_ONLINE;
    }
    else
    {
        devices_probe_ &= ~HW_GPS_ONLINE;
    }
}

void HeltecV4R8Board::deinitGPS()
{
    Serial1.end();
    digitalWrite(GPS_POWER_EN, HIGH);
    gps_receiver_protocol_ = gps::GpsReceiverProtocol::Unknown;
    setGPSOnline(false);
}

GPS& HeltecV4R8Board::getGPS()
{
    return gps_;
}

void HeltecV4R8Board::powerControl(PowerCtrlChannel_t channel, bool enable)
{
    if (channel == POWER_GPS)
    {
        digitalWrite(GPS_POWER_EN, enable ? LOW : HIGH);
        if (!enable)
        {
            Serial1.end();
            setGPSOnline(false);
        }
    }
    else if (channel == POWER_RADIO)
    {
        if (enable)
        {
            setFrontEndReceive();
        }
        else
        {
            setFrontEndShutdown();
        }
    }
}

bool HeltecV4R8Board::syncTimeFromGPS(uint32_t gps_task_interval_ms)
{
    (void)gps_task_interval_ms;
    if (!gps_.date.isValid() || !gps_.time.isValid() || gps_.date.age() > 5000U)
    {
        return false;
    }

    uint32_t epoch = 0;
    if (!sys::gnss_epoch(gps_.date.year(), gps_.date.month(), gps_.date.day(),
                         gps_.time.hour(), gps_.time.minute(),
                         gps_.time.second(), gps_.time.age(), epoch))
    {
        return false;
    }
    timeval time_value{};
    time_value.tv_sec = static_cast<time_t>(epoch);
    if (settimeofday(&time_value, nullptr) != 0)
    {
        return false;
    }
    (void)sys::observe_system_epoch(sys::EpochSource::Gnss, epoch);
    return true;
}

void HeltecV4R8Board::setFrontEndReceive()
{
    digitalWrite(VFEM_CTRL, HIGH);
    digitalWrite(PA_CSD, HIGH);
    digitalWrite(PA_CTX, HIGH);
    delayMicroseconds(2);
}

void HeltecV4R8Board::setFrontEndTransmit()
{
    digitalWrite(VFEM_CTRL, HIGH);
    digitalWrite(PA_CSD, HIGH);
    digitalWrite(PA_CTX, HIGH);
    delayMicroseconds(2);
}

void HeltecV4R8Board::setFrontEndShutdown()
{
    // Keep the FEM supply enabled and assert CSD low for KCT8103L sleep.
    // CPS is driven by SX1262 DIO2 through setDio2AsRfSwitch(true).
    digitalWrite(VFEM_CTRL, HIGH);
    digitalWrite(PA_CSD, LOW);
    digitalWrite(PA_CTX, HIGH);
}

} // namespace boards::heltec_v4_r8

BoardBase& board = ::boards::heltec_v4_r8::HeltecV4R8Board::instance();
