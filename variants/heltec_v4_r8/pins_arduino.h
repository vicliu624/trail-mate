#pragma once

#include <stdint.h>

#define DISP_WIDTH 240
#define DISP_HEIGHT 320

#define GPS_RX 39
#define GPS_TX 38
#define GPS_WAKE_UP -1
#define GPS_PPS 41
#define GPS_RST -1
#define GPS_POWER_EN 42

#define PA_CSD 2
#define PA_CTX 5
#define VFEM_CTRL 7

#define PIN_BUZZER 4

#define LORA_CS 8
#define LORA_SCK 9
#define LORA_MOSI 10
#define LORA_MISO 11
#define LORA_RST 12
#define LORA_BUSY 13
#define LORA_IRQ 14

#define DISP_RST 21
#define DISP_MOSI 15
#define DISP_SCK 16
#define DISP_MISO 45
#define DISP_CS 47
#define DISP_DC 48
#define DISP_BL 44

#define PIN_VEXT_EN 40
#define PIN_VEXT_EN_ACTIVE LOW

#define USER_BUTTON_PIN 0
#define USER_BUTTON_ACTIVE LOW
#define AUX_BUTTON_PIN 46
#define AUX_BUTTON_ACTIVE HIGH

#define SD_CS 3
#define SD_MISO DISP_MISO
#define SD_MOSI DISP_MOSI
#define SD_SCK DISP_SCK

#define I2C_SDA 17
#define I2C_SCL 18
#define PIN_TOUCH_SDA I2C_SDA
#define PIN_TOUCH_SCL I2C_SCL
#define PIN_TOUCH_IRQ -1
#define PIN_TOUCH_RST -1
#define BOARD_BAT_ADC 1

static const uint8_t TX = 43;
static const uint8_t RX = 44;
static const uint8_t SDA = I2C_SDA;
static const uint8_t SCL = I2C_SCL;
static const uint8_t SS = SD_CS;
static const uint8_t MOSI = SD_MOSI;
static const uint8_t MISO = SD_MISO;
static const uint8_t SCK = SD_SCK;

#define HAS_SD_CARD_SOCKET
