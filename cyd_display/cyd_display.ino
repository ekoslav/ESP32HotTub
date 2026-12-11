#include <Arduino.h>
#include <TFT_eSPI.h>
#include <esp_task_wdt.h>

#include "config.h"
#include "types.h"
#include "storage.h"
#include "transport.h"
#include "ui_screens.h"
#include "cyd_ota.h"

TFT_eSPI tft = TFT_eSPI();
CydConfig g_cydCfg;
TubStatus g_tubStatus;

static void initWatchdog() {
  esp_task_wdt_config_t twdtCfg = {
    .timeout_ms = CYD_WDT_TIMEOUT_MS,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  esp_task_wdt_reconfigure(&twdtCfg);
  if (esp_task_wdt_status(NULL) != ESP_OK) {
    esp_task_wdt_add(NULL);
  }
}

void setup() {
  Serial.begin(CYD_SERIAL_BAUD);
  initWatchdog();

  cydStorageInit();
  cydStorageLoad(g_cydCfg);

  uiInit(tft, g_cydCfg);
  transportInit(g_cydCfg);
  cydOtaInit(g_cydCfg);
  uiDrawCurrentScreen(tft, g_cydCfg, g_tubStatus);
}

void loop() {
  esp_task_wdt_reset();
  uint32_t nowMs = millis();

  transportUpdate(nowMs, g_cydCfg, g_tubStatus);
  uiUpdate(nowMs, tft, g_cydCfg, g_tubStatus);
  cydOtaUpdate();
}
