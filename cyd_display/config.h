#pragma once

#define CYD_FIRMWARE_VERSION "HTC_CYD_202612110808"

// Backlight, Speaker & LDR pins on ESP32-2432S028
#define PIN_TFT_BL 21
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
