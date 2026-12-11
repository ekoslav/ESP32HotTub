#include "web_server.h"
#include "web_ui.h"
#include "protocol.h"
#include "storage.h"
#include "relays.h"
#include "safety.h"
#include "heater_fsm.h"
#include "network.h"
#include "buzzer.h"
#include "logger.h"
#include "espnow_bridge.h"
#include "history_weather.h"

#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Update.h>

static AsyncWebServer s_server(80);
static AsyncWebSocket s_ws("/ws");
static AppConfig* s_cfg = nullptr;
static SystemState* s_state = nullptr;
static uint32_t s_lastWsPushMs = 0;
static bool s_otaUploadValid = false;
static uint32_t s_pendingRebootMs = 0;

static portMUX_TYPE s_wsLogMux = portMUX_INITIALIZER_UNLOCKED;
static constexpr size_t WS_LOG_Q_CAP = 8;
static String s_wsLogQueue[WS_LOG_Q_CAP];
static size_t s_wsLogHead = 0;
static size_t s_wsLogTail = 0;

static void sendPage(AsyncWebServerRequest* req, const char* bodyProgmem) {
  const size_t headLen = strlen_P(WEB_UI_SHARED_HEAD);
  const size_t bodyLen = strlen_P(bodyProgmem);
  const size_t totalLen = headLen + bodyLen;
  AsyncWebServerResponse* res = req->beginChunkedResponse("text/html",
    [headLen, bodyLen, bodyProgmem](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
      if (index < headLen) {
        size_t n = min(maxLen, headLen - index);
        memcpy_P(buffer, WEB_UI_SHARED_HEAD + index, n);
        return n;
      }
      size_t bIdx = index - headLen;
      if (bIdx < bodyLen) {
        size_t n = min(maxLen, bodyLen - bIdx);
        memcpy_P(buffer, bodyProgmem + bIdx, n);
        return n;
      }
      return 0;
    });
  (void)totalLen;
  req->send(res);
}

static void wsSafeBroadcast(const String& payload) {
  if (s_ws.count() == 0) return;
  for (auto& c : s_ws.getClients()) {
    if (c.status() == WS_CONNECTED) {
      if (c.canSend()) {
        c.text(payload);
      } else if (c.queueIsFull()) {
        c.close(1008, "Slow client");
      }
    }
  }
}

static void pushWsStatus(const AppConfig& cfg, const SystemState& state) {
  if (s_ws.count() == 0) return;
  String payload = "{\"type\":\"status\",\"data\":" + protocolBuildUiStatusJson(cfg, state) + "}";
  wsSafeBroadcast(payload);
}

void webServerNotifyLog(const char* line) {
  if (!line || s_ws.count() == 0) return;
  portENTER_CRITICAL(&s_wsLogMux);
  size_t next = (s_wsLogTail + 1) % WS_LOG_Q_CAP;
  if (next != s_wsLogHead) {
    s_wsLogQueue[s_wsLogTail] = line;
    s_wsLogTail = next;
  }
  portEXIT_CRITICAL(&s_wsLogMux);
}

static String buildConfigJson(const AppConfig& cfg) {
  JsonDocument doc;
  doc["ssid"] = cfg.ssid;
  doc["passwordSet"] = strlen(cfg.password) > 0;
  doc["deviceName"] = cfg.deviceName;
  doc["targetTemp"] = cfg.targetTemp;
  doc["heatOnOffset"] = cfg.heatOnOffset;
  doc["heatOffOffset"] = cfg.heatOffOffset;
  doc["ecoEnabled"] = cfg.ecoEnabled;
  doc["ecoProfile"] = static_cast<int>(cfg.ecoProfile);
  doc["ecoHeatOnMidPeak"] = cfg.ecoHeatOnMidPeak;
  doc["ecoTargetTemp"] = cfg.ecoTargetTemp;
  doc["ecoStartHour"] = cfg.ecoStartHour;
  doc["ecoStartMin"] = cfg.ecoStartMin;
  doc["ecoEndHour"] = cfg.ecoEndHour;
  doc["ecoEndMin"] = cfg.ecoEndMin;
  doc["ecoWeekendsOffPeak"] = cfg.ecoWeekendsOffPeak;
  doc["sensor1Offset"] = cfg.sensor1Offset;
  doc["sensor2Offset"] = cfg.sensor2Offset;
  doc["pullupOhms"] = cfg.pullupOhms;
  doc["sensor1R25Ohms"] = cfg.sensor1R25Ohms;
  doc["sensor2R25Ohms"] = cfg.sensor2R25Ohms;
  doc["heaterDisabled"] = cfg.heaterDisabled;
  doc["timezone"] = cfg.timezone;
  doc["otaBaseUrl"] = cfg.otaBaseUrl;
  doc["syslogServer"] = cfg.syslogServer;
  doc["syslogPort"] = cfg.syslogPort;
  doc["syslogPrefix"] = cfg.syslogPrefix;
  doc["weatherLocation"] = cfg.weatherLocation;
  doc["weatherLat"] = cfg.weatherLat;
  doc["weatherLon"] = cfg.weatherLon;
  doc["powerMode"] = static_cast<int>(cfg.powerMode);
  doc["heaterWatts"] = cfg.heaterWatts;
  doc["pump1LowWatts"] = cfg.pump1LowWatts;
  doc["pump1HighWatts"] = cfg.pump1HighWatts;
  doc["pump2Watts"] = cfg.pump2Watts;
  doc["pump3Watts"] = cfg.pump3Watts;
  doc["lightWatts"] = cfg.lightWatts;
  doc["idleWatts"] = cfg.idleWatts;
  doc["ctAmpsPerVolt"] = cfg.ctAmpsPerVolt;
  doc["lineVoltage"] = cfg.lineVoltage;
  JsonArray peers = doc["espnowPeers"].to<JsonArray>();
  JsonArray peerDetails = doc["espnowPeerDetails"].to<JsonArray>();
  uint32_t nowMs = millis();
  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    String macStr = espNowFormatMac(cfg.espnowPeers[i]);
    peers.add(macStr);
    JsonObject pd = peerDetails.add<JsonObject>();
    pd["mac"] = macStr;
    pd["name"] = cfg.espnowPeerNames[i][0] ? cfg.espnowPeerNames[i] : "Unnamed Controller";
    pd["online"] = espNowIsPeerOnline(i, nowMs);
    pd["rssi"] = espNowGetPeerRssi(i);
    pd["lastSeenSec"] = espNowGetPeerLastSeenSec(i, nowMs);
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static bool applyConfigJson(const String& body, AppConfig& cfg, SystemState& state, bool& wantReconnect) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;

  if (doc["ssid"].is<const char*>()) {
    strlcpy(cfg.ssid, doc["ssid"].as<const char*>(), sizeof(cfg.ssid));
  }
  if (doc["deviceName"].is<const char*>()) {
    strlcpy(cfg.deviceName, doc["deviceName"].as<const char*>(), sizeof(cfg.deviceName));
  }
  if (doc["password"].is<const char*>()) {
    const char* p = doc["password"].as<const char*>();
    if (p && strlen(p) > 0) {
      strlcpy(cfg.password, p, sizeof(cfg.password));
    }
  }
  if (doc["targetTemp"].is<float>() || doc["targetTemp"].is<int>()) {
    float t = doc["targetTemp"].as<float>();
    if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) cfg.targetTemp = t;
  }
  if (doc["heatOnOffset"].is<float>() || doc["heatOnOffset"].is<int>()) {
    float v = doc["heatOnOffset"].as<float>();
    if (v >= HEAT_ON_OFFSET_MIN_C && v <= HEAT_ON_OFFSET_MAX_C) cfg.heatOnOffset = v;
  }
  if (doc["heatOffOffset"].is<float>() || doc["heatOffOffset"].is<int>()) {
    float v = doc["heatOffOffset"].as<float>();
    if (v >= HEAT_OFF_OFFSET_MIN_C && v <= HEAT_OFF_OFFSET_MAX_C && v < cfg.heatOnOffset) {
      cfg.heatOffOffset = v;
    }
  }
  if (doc["ecoEnabled"].is<bool>()) cfg.ecoEnabled = doc["ecoEnabled"].as<bool>();
  if (doc["ecoProfile"].is<int>()) {
    cfg.ecoProfile = (doc["ecoProfile"].as<int>() == 0) ? EcoProfile::CUSTOM : EcoProfile::ONTARIO_TOU;
  }
  if (doc["ecoHeatOnMidPeak"].is<bool>()) cfg.ecoHeatOnMidPeak = doc["ecoHeatOnMidPeak"].as<bool>();
  if (doc["ecoTargetTemp"].is<float>() || doc["ecoTargetTemp"].is<int>()) {
    float t = doc["ecoTargetTemp"].as<float>();
    if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) cfg.ecoTargetTemp = t;
  }
  if (doc["sensor1Offset"].is<float>() || doc["sensor1Offset"].is<int>()) {
    float v = doc["sensor1Offset"].as<float>();
    if (v >= SENSOR_OFFSET_MIN_C && v <= SENSOR_OFFSET_MAX_C) cfg.sensor1Offset = v;
  }
  if (doc["sensor2Offset"].is<float>() || doc["sensor2Offset"].is<int>()) {
    float v = doc["sensor2Offset"].as<float>();
    if (v >= SENSOR_OFFSET_MIN_C && v <= SENSOR_OFFSET_MAX_C) cfg.sensor2Offset = v;
  }
  if (doc["pullupOhms"].is<uint32_t>() || doc["pullupOhms"].is<int>()) {
    uint32_t v = doc["pullupOhms"].as<uint32_t>();
    if (v >= 1000 && v <= 200000) cfg.pullupOhms = v;
  }
  if (doc["sensor1R25Ohms"].is<uint32_t>() || doc["sensor1R25Ohms"].is<int>()) {
    uint32_t v = doc["sensor1R25Ohms"].as<uint32_t>();
    if (v >= 1000 && v <= 200000) cfg.sensor1R25Ohms = v;
  }
  if (doc["sensor2R25Ohms"].is<uint32_t>() || doc["sensor2R25Ohms"].is<int>()) {
    uint32_t v = doc["sensor2R25Ohms"].as<uint32_t>();
    if (v >= 1000 && v <= 200000) cfg.sensor2R25Ohms = v;
  }
  if (doc["ecoStartHour"].is<int>()) cfg.ecoStartHour = constrain(doc["ecoStartHour"].as<int>(), 0, 23);
  if (doc["ecoStartMin"].is<int>()) cfg.ecoStartMin = constrain(doc["ecoStartMin"].as<int>(), 0, 59);
  if (doc["ecoEndHour"].is<int>()) cfg.ecoEndHour = constrain(doc["ecoEndHour"].as<int>(), 0, 23);
  if (doc["ecoEndMin"].is<int>()) cfg.ecoEndMin = constrain(doc["ecoEndMin"].as<int>(), 0, 59);
  if (doc["ecoWeekendsOffPeak"].is<bool>()) cfg.ecoWeekendsOffPeak = doc["ecoWeekendsOffPeak"].as<bool>();
  if (doc["timezone"].is<const char*>()) {
    strlcpy(cfg.timezone, doc["timezone"].as<const char*>(), sizeof(cfg.timezone));
    networkApplyTimezone(cfg.timezone);
  }
  if (doc["otaBaseUrl"].is<const char*>()) {
    strlcpy(cfg.otaBaseUrl, doc["otaBaseUrl"].as<const char*>(), sizeof(cfg.otaBaseUrl));
  }
  if (doc["syslogServer"].is<const char*>()) {
    strlcpy(cfg.syslogServer, doc["syslogServer"].as<const char*>(), sizeof(cfg.syslogServer));
  }
  if (doc["syslogPort"].is<int>()) {
    int p = doc["syslogPort"].as<int>();
    if (p >= 1 && p <= 65535) cfg.syslogPort = static_cast<uint16_t>(p);
  }
  if (doc["syslogPrefix"].is<const char*>()) {
    strlcpy(cfg.syslogPrefix, doc["syslogPrefix"].as<const char*>(), sizeof(cfg.syslogPrefix));
  }
  bool locChanged = false;
  bool weatherRefresh = false;
  if (doc["weatherLocation"].is<const char*>()) {
    const char* newLoc = doc["weatherLocation"].as<const char*>();
    if (strcmp(cfg.weatherLocation, newLoc) != 0) {
      strlcpy(cfg.weatherLocation, newLoc, sizeof(cfg.weatherLocation));
      locChanged = true;
      weatherRefresh = true;
    }
  }
  if (doc["weatherLat"].is<float>() || doc["weatherLat"].is<int>()) {
    float lat = doc["weatherLat"].as<float>();
    if (lat >= -90.0f && lat <= 90.0f && fabsf(lat - cfg.weatherLat) > 0.0001f) {
      cfg.weatherLat = lat;
      weatherRefresh = true;
    }
  }
  if (doc["weatherLon"].is<float>() || doc["weatherLon"].is<int>()) {
    float lon = doc["weatherLon"].as<float>();
    if (lon >= -180.0f && lon <= 180.0f && fabsf(lon - cfg.weatherLon) > 0.0001f) {
      cfg.weatherLon = lon;
      weatherRefresh = true;
    }
  }
  if (doc["powerMode"].is<int>()) {
    cfg.powerMode = (doc["powerMode"].as<int>() == 1) ? PowerMode::MEASURED_CT : PowerMode::ESTIMATE;
  }
  if (doc["heaterWatts"].is<int>()) cfg.heaterWatts = constrain(doc["heaterWatts"].as<int>(), 0, 15000);
  if (doc["pump1LowWatts"].is<int>()) cfg.pump1LowWatts = constrain(doc["pump1LowWatts"].as<int>(), 0, 5000);
  if (doc["pump1HighWatts"].is<int>()) cfg.pump1HighWatts = constrain(doc["pump1HighWatts"].as<int>(), 0, 5000);
  if (doc["pump2Watts"].is<int>()) cfg.pump2Watts = constrain(doc["pump2Watts"].as<int>(), 0, 5000);
  if (doc["pump3Watts"].is<int>()) cfg.pump3Watts = constrain(doc["pump3Watts"].as<int>(), 0, 5000);
  if (doc["lightWatts"].is<int>()) cfg.lightWatts = constrain(doc["lightWatts"].as<int>(), 0, 500);
  if (doc["idleWatts"].is<int>()) cfg.idleWatts = constrain(doc["idleWatts"].as<int>(), 0, 200);
  if (doc["ctAmpsPerVolt"].is<float>() || doc["ctAmpsPerVolt"].is<int>()) {
    float v = doc["ctAmpsPerVolt"].as<float>();
    if (v >= 1.0f && v <= 500.0f) cfg.ctAmpsPerVolt = v;
  }
  if (doc["lineVoltage"].is<float>() || doc["lineVoltage"].is<int>()) {
    float v = doc["lineVoltage"].as<float>();
    if (v >= 80.0f && v <= 260.0f) cfg.lineVoltage = v;
  }
  if (doc["heaterDisabled"].is<bool>()) {
    heaterSetDisabled(doc["heaterDisabled"].as<bool>(), cfg, state);
  }
  wantReconnect = doc["reconnectWifi"].is<bool>() && doc["reconnectWifi"].as<bool>();
  storageSaveConfig(cfg);
  if (weatherRefresh) {
    historyWeatherTriggerRefresh(cfg, locChanged);
  }
  (void)state;
  return true;
}

void webServerInit(AppConfig& cfg, SystemState& state) {
  s_cfg = &cfg;
  s_state = &state;

  DefaultHeaders::Instance().addHeader("Connection", "close");
  s_server.addHandler(&s_ws);

  // Multi-page UI routes
  s_server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) { sendPage(req, WEB_UI_CONTROL_BODY); });
  s_server.on("/graph", HTTP_GET, [](AsyncWebServerRequest* req) { sendPage(req, WEB_UI_GRAPH_BODY); });
  s_server.on("/settings", HTTP_GET, [](AsyncWebServerRequest* req) { sendPage(req, WEB_UI_SETTINGS_BODY); });
  s_server.on("/system", HTTP_GET, [](AsyncWebServerRequest* req) { sendPage(req, WEB_UI_SYSTEM_BODY); });

  s_server.on("/api/history", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "application/json", historyBuildJson(*s_cfg, *s_state));
  });

  // Status JSON (legacy + v2)
  s_server.on("/status.html", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (req->hasArg("action") && req->arg("action") == "status") {
      req->send(200, "application/json", protocolBuildUiStatusJson(*s_cfg, *s_state));
    } else {
      req->send(400, "text/plain", "Missing or invalid action parameter");
    }
  });
  s_server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "application/json", protocolBuildUiStatusJson(*s_cfg, *s_state));
  });

  // Legacy relay toggles
  s_server.on("/pump1lo", HTTP_GET, [](AsyncWebServerRequest* req) {
    relaysCyclePump1(*s_state);
    buzzerPlayClick();
    req->send(200, "text/plain", "OK");
  });
  s_server.on("/pump2", HTTP_GET, [](AsyncWebServerRequest* req) {
    relaysSetManualPump2(!s_state->demand.manualPump2, *s_state);
    buzzerPlayClick();
    req->send(200, "text/plain", "OK");
  });
  s_server.on("/pump3", HTTP_GET, [](AsyncWebServerRequest* req) {
    relaysSetManualPump3(!s_state->demand.manualPump3, *s_state);
    buzzerPlayClick();
    req->send(200, "text/plain", "OK");
  });
  s_server.on("/light", HTTP_GET, [](AsyncWebServerRequest* req) {
    relaysSetManualLight(!s_state->demand.manualLight, *s_state);
    buzzerPlayClick();
    req->send(200, "text/plain", "OK");
  });

  // Structured control API
  s_server.on("/api/control", HTTP_POST,
    [](AsyncWebServerRequest* req) { (void)req; },
    nullptr,
    [](AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
      if (index + len != total) return;
      String body(reinterpret_cast<const char*>(data), len);
      JsonDocument doc;
      if (deserializeJson(doc, body)) {
        req->send(400, "text/plain", "Invalid JSON");
        return;
      }
      if (doc["pump1"].is<const char*>()) {
        String p = doc["pump1"].as<String>();
        if (p == "off") relaysSetManualPump1(Pump1Speed::OFF, *s_state);
        else if (p == "low") relaysSetManualPump1(Pump1Speed::LOW_SPEED, *s_state);
        else if (p == "high") relaysSetManualPump1(Pump1Speed::HIGH_SPEED, *s_state);
        else if (p == "cycle") relaysCyclePump1(*s_state);
        buzzerPlayClick();
      }
      if (doc["pump2"].is<bool>()) { relaysSetManualPump2(doc["pump2"].as<bool>(), *s_state); buzzerPlayClick(); }
      if (doc["pump3"].is<bool>()) { relaysSetManualPump3(doc["pump3"].as<bool>(), *s_state); buzzerPlayClick(); }
      if (doc["lights"].is<bool>()) { relaysSetManualLight(doc["lights"].as<bool>(), *s_state); buzzerPlayClick(); }
      if (doc["targetTemp"].is<float>() || doc["targetTemp"].is<int>()) {
        float t = doc["targetTemp"].as<float>();
        if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) {
          s_cfg->targetTemp = t;
          storageSaveConfig(*s_cfg);
        }
      }
      if (doc["heaterDisabled"].is<bool>()) {
        heaterSetDisabled(doc["heaterDisabled"].as<bool>(), *s_cfg, *s_state);
      }
      if (doc["ecoEnabled"].is<bool>()) {
        s_cfg->ecoEnabled = doc["ecoEnabled"].as<bool>();
        storageSaveConfig(*s_cfg);
      }
      if (doc["clearFault"].is<bool>() && doc["clearFault"].as<bool>()) {
        safetyClearFaults(*s_state, *s_cfg);
      }
      req->send(200, "application/json", protocolBuildUiStatusJson(*s_cfg, *s_state));
    });

  // Config GET/POST + legacy /saveCfg
  s_server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "application/json", buildConfigJson(*s_cfg));
  });
  auto handleCfgPost = [](AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
    if (index + len != total) return;
    String body(reinterpret_cast<const char*>(data), len);
    bool reconn = false;
    if (applyConfigJson(body, *s_cfg, *s_state, reconn)) {
      req->send(200, "text/plain", reconn ? "Saved. Reconnecting WiFi..." : "Saved");
      if (reconn) networkReconnect(*s_cfg, *s_state);
    } else {
      req->send(400, "text/plain", "Bad Request");
    }
  };
  s_server.on("/api/config", HTTP_POST, [](AsyncWebServerRequest* req) { (void)req; }, nullptr, handleCfgPost);
  s_server.on("/saveCfg", HTTP_POST, [](AsyncWebServerRequest* req) { (void)req; }, nullptr, handleCfgPost);

  // Serial CLI over HTTP
  s_server.on("/serial", HTTP_POST,
    [](AsyncWebServerRequest* req) { (void)req; },
    nullptr,
    [](AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
      if (index + len != total) return;
      String body(reinterpret_cast<const char*>(data), len);
      JsonDocument doc;
      if (!deserializeJson(doc, body) && doc["command"].is<const char*>()) {
        String reply = protocolExecuteCommand(doc["command"].as<String>(), *s_cfg, *s_state);
        req->send(200, "text/plain", reply);
      } else {
        req->send(400, "text/plain", "Invalid command");
      }
    });

  // Logs API
  s_server.on("/api/logs", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "text/plain", loggerGetBuffer());
  });
  s_server.on("/api/logs", HTTP_DELETE, [](AsyncWebServerRequest* req) {
    loggerClear();
    req->send(200, "text/plain", "Cleared");
  });

  // Browser .bin OTA upload
  s_server.on("/update", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      bool ok = s_otaUploadValid && !Update.hasError();
      req->send(ok ? 200 : 500, "text/plain", ok ? "Update OK. Rebooting..." : "Update Failed");
      if (ok) {
        s_pendingRebootMs = millis();
      }
    },
    [](AsyncWebServerRequest* req, String filename, size_t index, uint8_t* data, size_t len, bool final) {
      (void)req;
      (void)filename;
      if (index == 0) {
        s_otaUploadValid = false;
        relaysAllOff(*s_state);
        if (len > 0 && data[0] != 0xE9) {
          logMessage(LogLevel::ERROR, "Web OTA rejected: invalid ESP32 magic byte");
          return;
        }
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
          logMessage(LogLevel::ERROR, "Web OTA Update.begin failed");
          return;
        }
        s_otaUploadValid = true;
        logMessage(LogLevel::UPDATE, "Web OTA upload started...");
      }
      if (s_otaUploadValid && len > 0) {
        if (Update.write(data, len) != len) {
          s_otaUploadValid = false;
          logMessage(LogLevel::ERROR, "Web OTA write failed");
        }
      }
      if (final && s_otaUploadValid) {
        if (!Update.end(true)) {
          s_otaUploadValid = false;
          logMessage(LogLevel::ERROR, "Web OTA end failed");
        } else {
          logMessage(LogLevel::UPDATE, "Web OTA verified, ready to reboot");
        }
      }
    });

  // Captive portal redirect in AP mode
  s_server.onNotFound([](AsyncWebServerRequest* req) {
    if (s_state->wifiState == WifiState::AP_CAPTIVE_PORTAL) {
      req->redirect("/");
    } else {
      req->send(404, "text/plain", "Not Found");
    }
  });

  s_server.begin();
  loggerSetWsCallback(webServerNotifyLog);
  logMessage(LogLevel::INFO, "Async Web Server started on port 80");
}

void webServerUpdate(uint32_t nowMs, const AppConfig& cfg, const SystemState& state) {
  if (s_pendingRebootMs > 0 && (nowMs - s_pendingRebootMs >= 300)) {
    ESP.restart();
  }
  s_ws.cleanupClients(2);

  // Flush queued log lines from loopTask only (never from async_tcp callbacks)
  for (int i = 0; i < 4; i++) {
    String line;
    bool hasLine = false;
    portENTER_CRITICAL(&s_wsLogMux);
    if (s_wsLogHead != s_wsLogTail) {
      line = s_wsLogQueue[s_wsLogHead];
      s_wsLogQueue[s_wsLogHead] = "";
      s_wsLogHead = (s_wsLogHead + 1) % WS_LOG_Q_CAP;
      hasLine = true;
    }
    portEXIT_CRITICAL(&s_wsLogMux);
    if (!hasLine) break;
    if (s_ws.count() > 0) {
      JsonDocument doc;
      doc["type"] = "log";
      doc["line"] = line;
      String out;
      serializeJson(doc, out);
      wsSafeBroadcast(out);
    }
  }

  if (nowMs - s_lastWsPushMs >= 2000) {
    s_lastWsPushMs = nowMs;
    pushWsStatus(cfg, state);
  }
}
