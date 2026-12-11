#include "transport.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

struct QueuedEspNowStatus {
  EspNowStatusPacket pkt;
  int8_t rssi;
};

static String s_serialLine;
static uint32_t s_espNowSeq = 0;
static bool s_espNowActive = false;
static QueueHandle_t s_espNowQueue = nullptr;
static QueueHandle_t s_httpStatusQueue = nullptr;
static QueueHandle_t s_httpCmdQueue = nullptr;
static TaskHandle_t s_httpTaskHandle = nullptr;
static portMUX_TYPE s_httpCfgMux = portMUX_INITIALIZER_UNLOCKED;
static char s_httpControllerIp[40] = "";
static bool s_httpPollEnabled = false;
static volatile bool s_forceWifiReconnect = false;
static TubStatus* s_statusRef = nullptr;
static bool s_wifiEventsHooked = false;

struct HttpCmdItem {
  char json[96];
};

static void onWifiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      Serial.println("[WIFI] STA connected");
      break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      Serial.printf("[WIFI] Got IP: %s RSSI=%d\n",
                    WiFi.localIP().toString().c_str(), WiFi.RSSI());
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      Serial.printf("[WIFI] STA disconnected reason=%d\n",
                    info.wifi_sta_disconnected.reason);
      break;
    default:
      break;
  }
}

static const char* heaterEnumToStr(uint8_t h) {
  switch (h) {
    case 0: return "IDLE";
    case 1: return "DISABLED";
    case 2: return "PRE_PURGE";
    case 3: return "HEATING";
    case 4: return "COOLDOWN";
    case 5: return "LOCKOUT";
    default: return "UNKNOWN";
  }
}

static void faultMaskToStr(uint16_t mask, char* out, size_t len) {
  if (mask == 0) {
    strlcpy(out, "NONE", len);
    return;
  }
  static const struct { uint16_t bit; const char* name; } kFaults[] = {
    {0x0001, "SENSOR1_FAULT"},
    {0x0002, "SENSOR2_FAULT"},
    {0x0004, "WATER_OVERHEAT"},
    {0x0008, "OUTLET_HILIMIT"},
    {0x0010, "LOW_FLOW_DELTA"},
    {0x0020, "RELAY_INTERLOCK"},
  };
  out[0] = '\0';
  for (const auto& f : kFaults) {
    if (mask & f.bit) {
      if (out[0] != '\0') strlcat(out, ", ", len);
      strlcat(out, f.name, len);
    }
  }
  if (out[0] == '\0') snprintf(out, len, "0x%04X", mask);
}

static void onEspNowRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  if (!data || len != sizeof(EspNowStatusPacket) || !s_espNowQueue) return;
  EspNowStatusPacket pkt;
  memcpy(&pkt, data, sizeof(pkt));
  if (pkt.magic != ESPNOW_MAGIC || pkt.version != ESPNOW_PROTO_VER ||
      pkt.msgType != static_cast<uint8_t>(EspNowMsgType::STATUS_TELEMETRY)) {
    return;
  }
  QueuedEspNowStatus item;
  item.pkt = pkt;
  item.rssi = (info && info->rx_ctrl) ? static_cast<int8_t>(info->rx_ctrl->rssi) : -100;
  xQueueSend(s_espNowQueue, &item, 0);
}

static void parseStatusJson(const String& jsonStr, TubStatus& st) {
  JsonDocument doc;
  if (deserializeJson(doc, jsonStr)) return;

  st.valid = true;
  st.lastRxMs = millis();

  if (doc["ct"].is<float>() || doc["ct"].is<int>()) st.waterTemp = doc["ct"].as<float>();
  else if (doc["current_temp"].is<const char*>()) st.waterTemp = doc["current_temp"].as<String>().toFloat();

  if (doc["t2"].is<float>() || doc["t2"].is<int>()) st.outletTemp = doc["t2"].as<float>();
  else if (doc["temp2"].is<const char*>()) st.outletTemp = doc["temp2"].as<String>().toFloat();

  if (doc["tt"].is<float>() || doc["tt"].is<int>()) st.targetTemp = doc["tt"].as<float>();
  else if (doc["target_temp"].is<const char*>()) st.targetTemp = doc["target_temp"].as<String>().toFloat();

  if (doc["effective_tt"].is<float>() || doc["effective_tt"].is<int>()) st.effectiveTarget = doc["effective_tt"].as<float>();
  else if (doc["effective_target"].is<const char*>()) st.effectiveTarget = doc["effective_target"].as<String>().toFloat();
  else st.effectiveTarget = st.targetTemp;

  if (doc["pump1"].is<const char*>()) {
    String p = doc["pump1"].as<String>();
    st.pump1 = (p == "high") ? 2 : (p == "low" ? 1 : 0);
  }
  if (doc["relay_pump2"].is<int>()) st.pump2 = doc["relay_pump2"].as<int>() != 0;
  else if (doc["pump2"].is<const char*>()) st.pump2 = doc["pump2"].as<String>() == "on";

  if (doc["relay_pump3"].is<int>()) st.pump3 = doc["relay_pump3"].as<int>() != 0;
  else if (doc["pump3"].is<const char*>()) st.pump3 = doc["pump3"].as<String>() == "on";

  if (doc["lights"].is<bool>()) st.lights = doc["lights"].as<bool>();
  else if (doc["lights"].is<const char*>()) st.lights = doc["lights"].as<String>() == "on";

  if (doc["heater"].is<bool>()) st.heaterOn = doc["heater"].as<bool>();
  if (doc["heaterDisabled"].is<bool>()) st.heaterDisabled = doc["heaterDisabled"].as<bool>();
  if (doc["overheat"].is<bool>()) st.overheat = doc["overheat"].as<bool>();
  if (doc["freezing"].is<bool>()) st.freezing = doc["freezing"].as<bool>();
  if (doc["ecoEnabled"].is<bool>()) st.ecoEnabled = doc["ecoEnabled"].as<bool>();
  if (doc["ecoActive"].is<bool>()) st.ecoActive = doc["ecoActive"].as<bool>();

  if (doc["heaterState"].is<const char*>()) strlcpy(st.heaterState, doc["heaterState"].as<const char*>(), sizeof(st.heaterState));
  else if (doc["heaterStatus"].is<const char*>()) strlcpy(st.heaterState, doc["heaterStatus"].as<const char*>(), sizeof(st.heaterState));

  if (doc["fault"].is<const char*>()) strlcpy(st.fault, doc["fault"].as<const char*>(), sizeof(st.fault));
  if (doc["touPeriod"].is<const char*>()) strlcpy(st.touPeriod, doc["touPeriod"].as<const char*>(), sizeof(st.touPeriod));
  if (doc["deviceName"].is<const char*>()) strlcpy(st.deviceName, doc["deviceName"].as<const char*>(), sizeof(st.deviceName));

  if (doc["datetime"].is<const char*>()) {
    const char* dt = doc["datetime"].as<const char*>();
    // Format: YYYY-MM-DDTHH:MM:SS -> extract HH:MM
    if (dt && strlen(dt) >= 16) {
      snprintf(st.clockStr, sizeof(st.clockStr), "%.5s", dt + 11);
    }
  }
}

static void setupEspNow(const CydConfig& cfg) {
  if (!s_espNowQueue) {
    s_espNowQueue = xQueueCreate(6, sizeof(QueuedEspNowStatus));
  }
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(cfg.espnowChannel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (s_espNowActive) {
    esp_now_deinit();
    s_espNowActive = false;
  }
  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onEspNowRecv);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, cfg.controllerMac, 6);
    peer.channel = 0;
    peer.encrypt = false;
    esp_now_add_peer(&peer);
    s_espNowActive = true;
  }
}

static void httpWorkerTask(void* arg) {
  (void)arg;
  uint32_t lastPollMs = 0;
  for (;;) {
    bool enabled = false;
    char ip[40] = "";
    portENTER_CRITICAL(&s_httpCfgMux);
    enabled = s_httpPollEnabled;
    strlcpy(ip, s_httpControllerIp, sizeof(ip));
    portEXIT_CRITICAL(&s_httpCfgMux);

    if (enabled && WiFi.status() == WL_CONNECTED && ip[0] != '\0') {
      // Drain any pending control commands first
      HttpCmdItem cmd;
      while (s_httpCmdQueue && xQueueReceive(s_httpCmdQueue, &cmd, 0) == pdTRUE) {
        HTTPClient http;
        http.setReuse(false);
        http.setConnectTimeout(1500);
        http.setTimeout(1500);
        String url = String("http://") + ip + "/api/control";
        if (http.begin(url)) {
          http.addHeader("Content-Type", "application/json");
          int code = http.POST(String(cmd.json));
          if (code == 200) {
            TubStatus st;
            parseStatusJson(http.getString(), st);
            if (st.valid && s_httpStatusQueue) {
              xQueueOverwrite(s_httpStatusQueue, &st);
            }
          }
          http.end();
        }
      }

      uint32_t nowMs = millis();
      if (lastPollMs == 0 || (nowMs - lastPollMs >= CYD_HTTP_POLL_MS)) {
        lastPollMs = nowMs;
        static uint8_t s_consecFails = 0;
        HTTPClient http;
        http.setReuse(false);
        http.setConnectTimeout(1500);
        http.setTimeout(1500);
        String url = String("http://") + ip + "/api/status";
        if (http.begin(url)) {
          int code = http.GET();
          if (code == 200) {
            s_consecFails = 0;
            TubStatus st;
            parseStatusJson(http.getString(), st);
            if (st.valid && s_httpStatusQueue) {
              xQueueOverwrite(s_httpStatusQueue, &st);
            }
          } else {
            s_consecFails++;
            Serial.printf("[HTTP] GET %s failed: %d (fails=%u)\n", url.c_str(), code, s_consecFails);
            if (s_consecFails >= 5) {
              s_consecFails = 0;
              s_forceWifiReconnect = true;
            }
          }
          http.end();
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void transportInit(const CydConfig& cfg) {
  if (!s_wifiEventsHooked) {
    WiFi.onEvent(onWifiEvent);
    s_wifiEventsHooked = true;
  }
  if (!s_httpStatusQueue) {
    s_httpStatusQueue = xQueueCreate(1, sizeof(TubStatus));
  }
  if (!s_httpCmdQueue) {
    s_httpCmdQueue = xQueueCreate(8, sizeof(HttpCmdItem));
  }
  transportReconfigure(cfg);
  if (!s_httpTaskHandle) {
    xTaskCreatePinnedToCore(httpWorkerTask, "cyd_http", 6144, nullptr, 1, &s_httpTaskHandle, 0);
  }
}

void transportReconfigure(const CydConfig& cfg) {
  portENTER_CRITICAL(&s_httpCfgMux);
  s_httpPollEnabled = (cfg.transport == TransportMode::WIFI_HTTP);
  strlcpy(s_httpControllerIp, cfg.controllerIp, sizeof(s_httpControllerIp));
  portEXIT_CRITICAL(&s_httpCfgMux);
  if (s_espNowActive) {
    esp_now_deinit();
    s_espNowActive = false;
  }

  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    if (strlen(cfg.ssid) > 0) {
      WiFi.begin(cfg.ssid, cfg.password);  // Keep WiFi up for CYD OTA updates
    } else {
      WiFi.disconnect(false);
    }
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    setupEspNow(cfg);
  } else if (cfg.transport == TransportMode::WIFI_HTTP) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    if (strlen(cfg.ssid) > 0) {
      WiFi.begin(cfg.ssid, cfg.password);
    }
  }
}

static void sendEspNowCmd(const CydConfig& cfg, EspNowCmdCode code, float fArg, uint8_t bArg);

void transportUpdate(uint32_t nowMs, const CydConfig& cfg, TubStatus& status) {
  s_statusRef = &status;

  // Keep WiFi alive in SERIAL_WIRED and WIFI_HTTP modes so web UI & OTA stay reachable
  if (cfg.transport != TransportMode::ESPNOW_WIRELESS &&
      strlen(cfg.ssid) > 0 &&
      (s_forceWifiReconnect || WiFi.status() != WL_CONNECTED)) {
    static uint32_t s_lastWifiRetryMs = 0;
    if (s_forceWifiReconnect || (nowMs - s_lastWifiRetryMs >= 15000)) {
      s_forceWifiReconnect = false;
      s_lastWifiRetryMs = nowMs;
      Serial.printf("[WIFI] Reconnecting (status=%d)...\n", WiFi.status());
      WiFi.disconnect(false);
      WiFi.setSleep(false);
      WiFi.setTxPower(WIFI_POWER_15dBm);
      WiFi.begin(cfg.ssid, cfg.password);
    }
  }

  // Always check Serial for [STATUS] JSON when in SERIAL_WIRED mode
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    while (Serial.available()) {
      char c = static_cast<char>(Serial.read());
      if (c == '\n') {
        s_serialLine.trim();
        if (s_serialLine.startsWith("[STATUS] ")) {
          parseStatusJson(s_serialLine.substring(9), status);
        }
        s_serialLine = "";
      } else if (c != '\r' && s_serialLine.length() < 768) {
        s_serialLine += c;
      }
    }
    return;
  }

  if (cfg.transport == TransportMode::ESPNOW_WIRELESS && s_espNowQueue) {
    QueuedEspNowStatus item;
    while (xQueueReceive(s_espNowQueue, &item, 0) == pdTRUE) {
      const EspNowStatusPacket& pkt = item.pkt;
      status.valid = true;
      status.lastRxMs = nowMs;
      status.espnowRssi = item.rssi;
      status.waterTemp = pkt.ct;
      status.outletTemp = pkt.t2;
      status.targetTemp = pkt.tt;
      status.effectiveTarget = pkt.effectiveTt;
      status.pump1 = pkt.pump1;
      status.pump2 = pkt.pump2 != 0;
      status.pump3 = pkt.pump3 != 0;
      status.lights = pkt.lights != 0;
      status.heaterDisabled = (pkt.flags & 0x01) != 0;
      status.overheat = (pkt.flags & 0x02) != 0;
      status.freezing = (pkt.flags & 0x04) != 0;
      status.ecoActive = (pkt.flags & 0x08) != 0;
      status.heaterOn = (pkt.heaterState == 3);
      strlcpy(status.heaterState, heaterEnumToStr(pkt.heaterState), sizeof(status.heaterState));
      faultMaskToStr(pkt.faultMask, status.fault, sizeof(status.fault));
      char nameBuf[25];
      memcpy(nameBuf, pkt.deviceName, 24);
      nameBuf[24] = '\0';
      strlcpy(status.deviceName, nameBuf, sizeof(status.deviceName));
    }

    // Auto-scan WiFi channels 1..13 if no ESP-NOW packet received recently, or send 10s heartbeat
    static uint32_t s_lastScanStepMs = 0;
    static uint32_t s_lastHeartbeatMs = 0;
    static uint8_t s_scanCh = 0;
    if ((!status.valid || (nowMs - status.lastRxMs >= 15000)) && (nowMs - s_lastScanStepMs >= 250)) {
      s_lastScanStepMs = nowMs;
      s_scanCh = (s_scanCh % 13) + 1;
      esp_wifi_set_promiscuous(true);
      esp_wifi_set_channel(s_scanCh, WIFI_SECOND_CHAN_NONE);
      esp_wifi_set_promiscuous(false);
      sendEspNowCmd(cfg, EspNowCmdCode::PING, 0, 0);
    } else if (status.valid && (nowMs - s_lastHeartbeatMs >= 10000)) {
      s_lastHeartbeatMs = nowMs;
      sendEspNowCmd(cfg, EspNowCmdCode::PING, 0, 0);
    }
    return;
  }

  if (cfg.transport == TransportMode::WIFI_HTTP && s_httpStatusQueue) {
    portENTER_CRITICAL(&s_httpCfgMux);
    s_httpPollEnabled = true;
    strlcpy(s_httpControllerIp, cfg.controllerIp, sizeof(s_httpControllerIp));
    portEXIT_CRITICAL(&s_httpCfgMux);
    TubStatus latest;
    if (xQueueReceive(s_httpStatusQueue, &latest, 0) == pdTRUE) {
      status = latest;
    }
  }
}

static void sendEspNowCmd(const CydConfig& cfg, EspNowCmdCode code, float fArg, uint8_t bArg) {
  if (!s_espNowActive) return;
  EspNowCmdPacket pkt = {};
  pkt.magic = ESPNOW_MAGIC;
  pkt.version = ESPNOW_PROTO_VER;
  pkt.msgType = static_cast<uint8_t>(EspNowMsgType::COMMAND);
  pkt.seq = ++s_espNowSeq;
  pkt.cmdCode = static_cast<uint8_t>(code);
  pkt.floatArg = fArg;
  pkt.boolArg = bArg;
  if (cfg.displayName[0] != '\0') {
    strlcpy(pkt.senderName, cfg.displayName, sizeof(pkt.senderName));
  } else {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(pkt.senderName, sizeof(pkt.senderName), "CYD %02X%02X", mac[4], mac[5]);
  }
  esp_now_send(cfg.controllerMac, reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
}

static void sendHttpControl(const CydConfig& cfg, const String& jsonBody) {
  (void)cfg;
  if (WiFi.status() != WL_CONNECTED || !s_httpCmdQueue) return;
  HttpCmdItem item;
  strlcpy(item.json, jsonBody.c_str(), sizeof(item.json));
  xQueueSend(s_httpCmdQueue, &item, 0);
}

void transportSendTargetTemp(const CydConfig& cfg, float tempC) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.printf("settargettemperature %.1f\n", tempC);
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::SET_TARGET_TEMP, tempC, 0);
  } else {
    sendHttpControl(cfg, "{\"targetTemp\":" + String(tempC, 1) + "}");
  }
}

void transportCyclePump1(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("pump1 cycle");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::CYCLE_PUMP1, 0, 0);
  } else {
    sendHttpControl(cfg, "{\"pump1\":\"cycle\"}");
  }
}

void transportTogglePump2(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("pump2 toggle");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::TOGGLE_PUMP2, 0, 0);
  } else if (s_statusRef) {
    sendHttpControl(cfg, String("{\"pump2\":") + (!s_statusRef->pump2 ? "true" : "false") + "}");
  }
}

void transportTogglePump3(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("pump3 toggle");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::TOGGLE_PUMP3, 0, 0);
  } else if (s_statusRef) {
    sendHttpControl(cfg, String("{\"pump3\":") + (!s_statusRef->pump3 ? "true" : "false") + "}");
  }
}

void transportToggleLight(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("lights toggle");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::TOGGLE_LIGHT, 0, 0);
  } else if (s_statusRef) {
    sendHttpControl(cfg, String("{\"lights\":") + (!s_statusRef->lights ? "true" : "false") + "}");
  }
}

void transportSetHeaterDisabled(const CydConfig& cfg, bool disabled) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.printf("disableheater %s\n", disabled ? "on" : "off");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::SET_HEATER_DISABLED, 0, disabled ? 1 : 0);
  } else {
    sendHttpControl(cfg, String("{\"heaterDisabled\":") + (disabled ? "true" : "false") + "}");
  }
}

void transportSetEcoMode(const CydConfig& cfg, bool enabled) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.printf("ecomode %s\n", enabled ? "on" : "off");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::SET_ECO_MODE, 0, enabled ? 1 : 0);
  } else {
    sendHttpControl(cfg, String("{\"ecoEnabled\":") + (enabled ? "true" : "false") + "}");
  }
}

void transportClearFault(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("clearfault");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::CLEAR_FAULT, 0, 0);
  } else {
    sendHttpControl(cfg, "{\"clearFault\":true}");
  }
}

void transportProvisionMainWifi(const char* ssid, const char* password) {
  Serial.printf("setwifiname %s\n", ssid);
  delay(20);
  Serial.printf("setwifipassword %s\n", password);
  delay(20);
  Serial.println("connectwifi");
}

void transportRequestStatus(const CydConfig& cfg) {
  if (cfg.transport == TransportMode::SERIAL_WIRED) {
    Serial.println("status");
  } else if (cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    sendEspNowCmd(cfg, EspNowCmdCode::PING, 0, 0);
  }
}

bool transportIsWifiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

String transportGetLocalIp() {
  return (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "0.0.0.0";
}

String transportGetMacString() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}
