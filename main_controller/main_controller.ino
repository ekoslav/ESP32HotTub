#include <Arduino.h>
#include <esp_task_wdt.h>

#include "config.h"
#include "pins.h"
#include "types.h"
#include "logger.h"
#include "storage.h"
#include "sensors.h"
#include "buzzer.h"
#include "relays.h"
#include "safety.h"
#include "heater_fsm.h"
#include "scheduler.h"
#include "network.h"
#include "espnow_bridge.h"
#include "protocol.h"
#include "web_server.h"
#include "ota.h"
#include "history_weather.h"
#include "power_meter.h"

AppConfig g_cfg;
SystemState g_state;

static void initWatchdog() {
  esp_task_wdt_config_t twdtCfg = {
    .timeout_ms = WDT_TIMEOUT_MS,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  esp_task_wdt_reconfigure(&twdtCfg);
  if (esp_task_wdt_status(NULL) != ESP_OK) {
    esp_task_wdt_add(NULL);
  }
}

static const char* resetReasonToString(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "(POWERON) - Normal power-on / USB plug-in";
    case ESP_RST_EXT:       return "(EXT) - External reset pin";
    case ESP_RST_SW:        return "(SW) - Normal software reboot (OTA update or reboot command)";
    case ESP_RST_PANIC:     return "(PANIC) - Software exception / crash panic";
    case ESP_RST_INT_WDT:   return "(INT_WDT) - Interrupt watchdog timeout";
    case ESP_RST_TASK_WDT:  return "(TASK_WDT) - 10s Task Watchdog timeout";
    case ESP_RST_WDT:       return "(WDT) - Other watchdog reset";
    case ESP_RST_DEEPSLEEP: return "(DEEPSLEEP) - Wake from deep sleep";
    case ESP_RST_BROWNOUT:  return "(BROWNOUT) - Supply voltage brownout dip";
    default:                return "(UNKNOWN) - Unknown reset reason";
  }
}

void setup() {
  relaysInit();
  Serial.begin(USB_SERIAL_BAUD);
  Serial2.begin(TOP_UART_BAUD, SERIAL_8N1, PIN_UART2_RX, PIN_UART2_TX);
  loggerInit(LOG_RING_BUFFER_SIZE);

  g_state.resetReason = esp_reset_reason();
  logMessage(LogLevel::INFO, "Hot Tub Main Controller %s booting (resetReason=%d %s)",
             FIRMWARE_VERSION, static_cast<int>(g_state.resetReason),
             resetReasonToString(g_state.resetReason));

  initWatchdog();
  storageInit();
  storageLoadConfig(g_cfg);
  sensorsInit();
  buzzerInit();
  buzzerPlayStartup();

  networkInit(g_cfg, g_state);
  loggerConfigureSyslog(g_cfg, g_state);
  espNowInit(g_cfg);
  protocolInit();
  protocolSetOtaHook(otaHandleCliCommand);
  webServerInit(g_cfg, g_state);
  otaInit(g_state);

  schedulerInit();
  safetyInit(g_cfg, g_state);
  heaterInit(g_cfg, g_state);
  powerMeterInit();
  historyWeatherInit(g_cfg);
}

void loop() {
  esp_task_wdt_reset();
  uint32_t nowMs = millis();
  g_state.uptimeMs = nowMs;

  sensorsUpdate(nowMs, g_cfg, g_state.sensors);
  safetyUpdate(nowMs, g_cfg, g_state);
  schedulerUpdate(nowMs, g_cfg, g_state);
  heaterUpdate(nowMs, g_cfg, g_state);
  relaysUpdate(nowMs, g_state, g_cfg);
  powerMeterUpdate(nowMs, g_cfg, g_state);
  buzzerUpdate(nowMs);
  networkUpdate(nowMs, g_cfg, g_state);
  espNowUpdate(nowMs, g_cfg, g_state);
  protocolUpdate(nowMs, g_cfg, g_state);
  webServerUpdate(nowMs, g_cfg, g_state);
  historyWeatherUpdate(nowMs, g_cfg, g_state);
  otaUpdate();
}
