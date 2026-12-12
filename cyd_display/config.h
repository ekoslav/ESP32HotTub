#pragma once

#define CYD_FIRMWARE_VERSION "HTC_CYD_202612111910"

// Board Profile Selection (default: ESP32-2432S028R 2.8" Resistive)
// Build for 3.2" Capacitive with: -DBOARD_CYD_32_CAPACITIVE
#if !defined(BOARD_CYD_32_CAPACITIVE) && !defined(BOARD_CYD_28_RESISTIVE)
#define BOARD_CYD_28_RESISTIVE 1
#endif

// Backlight, Speaker & LDR pins
#if defined(BOARD_CYD_32_CAPACITIVE)
  #define CYD_BOARD_NAME "ESP32-2432S032C (3.2\" CapTouch)"
  #define PIN_TFT_BL 27
  #define GT911_SDA  33
  #define GT911_SCL  32
  #define GT911_RST  25
  #define GT911_INT  21
#else
  #define CYD_BOARD_NAME "ESP32-2432S028R (2.8\" ResTouch)"
  #define PIN_TFT_BL 21
#endif

#define PIN_CYD_SPEAKER 26
#define PIN_CYD_LDR 34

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
