#pragma once

#define CYD_FIRMWARE_VERSION "HTC_CYD_202612111910"

// Board Profile Selection (default: ESP32-2432S028R 2.8" Resistive)
// Build for 3.2" Capacitive with: -DBOARD_CYD_32_CAPACITIVE
// Build for S3 2.8" Capacitive (FBBA0125-002 / ES3C28P) with: -DBOARD_CYD_S3_28C
#if !defined(BOARD_CYD_32_CAPACITIVE) && !defined(BOARD_CYD_28_RESISTIVE) && !defined(BOARD_CYD_S3_28C)
#define BOARD_CYD_28_RESISTIVE 1
#endif

// Backlight, Touch, Speaker & LDR pins
#if defined(BOARD_CYD_S3_28C)
  #define CYD_BOARD_NAME "ESP32-S3 2.8\" CapTouch (FBBA0125-002)"
  #define PIN_TFT_BL 45
  #define CAP_TOUCH_SDA 16
  #define CAP_TOUCH_SCL 15
  #define CAP_TOUCH_RST 18
  #define CAP_TOUCH_INT 17
  // ES8311 I2S Audio Codec + Amp (shared I2C SDA=16, SCL=15, addr=0x18)
  #define PIN_AUDIO_EN  1   // LOW = Enabled
  #define PIN_I2S_MCK   4
  #define PIN_I2S_SCK   5
  #define PIN_I2S_DO    8
  #define PIN_I2S_LRC   7
  #define ES8311_ADDR   0x18
  // Note: GPIO 26..37 are reserved by Flash/Octal PSRAM on S3 N16R8
#elif defined(BOARD_CYD_32_CAPACITIVE)
  #define CYD_BOARD_NAME "ESP32-2432S032C (3.2\" CapTouch)"
  #define PIN_TFT_BL 27
  #define CAP_TOUCH_SDA 33
  #define CAP_TOUCH_SCL 32
  #define CAP_TOUCH_RST 25
  #define CAP_TOUCH_INT 21
  #define PIN_CYD_SPEAKER 26
  #define PIN_CYD_LDR 34
#else
  #define CYD_BOARD_NAME "ESP32-2432S028R (2.8\" ResTouch)"
  #define PIN_TFT_BL 21
  #define PIN_CYD_SPEAKER 26
  #define PIN_CYD_LDR 34
#endif

// Serial link to main_controller (4-pin JST next to USB: VIN, TX, RX, GND)
#define CYD_SERIAL_BAUD 115200

// Watchdog & UI timings
#define CYD_WDT_TIMEOUT_MS 10000
#define CYD_TOUCH_DEBOUNCE_MS 220
#define CYD_HTTP_POLL_MS 2000
#define CYD_DEFAULT_BRIGHTNESS 220

// ESP-NOW protocol constants (must match main_controller/espnow_bridge.h)
#define ESPNOW_MAGIC 0x4854
#define ESPNOW_PROTO_VER 1
