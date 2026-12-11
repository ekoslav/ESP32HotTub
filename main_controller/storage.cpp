#include "storage.h"
#include "logger.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

static const char* CONFIG_PATH = "/config.json";
static const char* CONFIG_TMP_PATH = "/config.tmp";

static bool parseMacString(const char* str, uint8_t mac[6]) {
  if (!str) return false;
  int v[6];
  if (sscanf(str, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
    return false;
  }
  for (int i = 0; i < 6; i++) {
    if (v[i] < 0 || v[i] > 255) return false;
    mac[i] = static_cast<uint8_t>(v[i]);
  }
  return true;
}

static void formatMacString(const uint8_t mac[6], char* out, size_t len) {
  snprintf(out, len, "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool storageInit() {
  if (!LittleFS.begin(true)) {
    logMessage(LogLevel::ERROR, "LittleFS mount failed");
    return false;
  }
  return true;
}

void storageLoadDefaults(AppConfig& cfg) {
  cfg = AppConfig{};
  cfg.filterCycles[0] = {false, 8, 0, 60};
  cfg.filterCycles[1] = {false, 20, 0, 60};
}

bool storageLoadConfig(AppConfig& cfg) {
  storageLoadDefaults(cfg);
  if (!LittleFS.exists(CONFIG_PATH)) {
    logMessage(LogLevel::INFO, "No config file found, using defaults");
    return false;
  }

  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) {
    logMessage(LogLevel::ERROR, "Failed to open config file for reading");
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) {
    logMessage(LogLevel::ERROR, "Config JSON parse error: %s", err.c_str());
    return false;
  }

  if (doc["ssid"].is<const char*>()) {
    strlcpy(cfg.ssid, doc["ssid"].as<const char*>(), sizeof(cfg.ssid));
  }
  if (doc["password"].is<const char*>()) {
    strlcpy(cfg.password, doc["password"].as<const char*>(), sizeof(cfg.password));
  }
  if (doc["deviceName"].is<const char*>()) {
    strlcpy(cfg.deviceName, doc["deviceName"].as<const char*>(), sizeof(cfg.deviceName));
  }
  if (doc["targetTemp"].is<float>() || doc["targetTemp"].is<int>()) {
    float t = doc["targetTemp"].as<float>();
    if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) {
      cfg.targetTemp = t;
    }
  }
  if (doc["heatOnOffset"].is<float>() || doc["heatOnOffset"].is<int>()) {
    float v = doc["heatOnOffset"].as<float>();
    if (v >= HEAT_ON_OFFSET_MIN_C && v <= HEAT_ON_OFFSET_MAX_C) {
      cfg.heatOnOffset = v;
    }
  }
  if (doc["heatOffOffset"].is<float>() || doc["heatOffOffset"].is<int>()) {
    float v = doc["heatOffOffset"].as<float>();
    if (v >= HEAT_OFF_OFFSET_MIN_C && v <= HEAT_OFF_OFFSET_MAX_C && v < cfg.heatOnOffset) {
      cfg.heatOffOffset = v;
    }
  }

  if (doc["ecoEnabled"].is<bool>()) cfg.ecoEnabled = doc["ecoEnabled"].as<bool>();
  if (doc["ecoProfile"].is<int>()) {
    int p = doc["ecoProfile"].as<int>();
    cfg.ecoProfile = (p == static_cast<int>(EcoProfile::CUSTOM)) ? EcoProfile::CUSTOM : EcoProfile::ONTARIO_TOU;
  }
  if (doc["ecoHeatOnMidPeak"].is<bool>()) cfg.ecoHeatOnMidPeak = doc["ecoHeatOnMidPeak"].as<bool>();
  if (doc["ecoTargetTemp"].is<float>() || doc["ecoTargetTemp"].is<int>()) {
    float t = doc["ecoTargetTemp"].as<float>();
    if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) cfg.ecoTargetTemp = t;
  }
  if (doc["ecoStartHour"].is<int>()) cfg.ecoStartHour = constrain(doc["ecoStartHour"].as<int>(), 0, 23);
  if (doc["ecoStartMin"].is<int>()) cfg.ecoStartMin = constrain(doc["ecoStartMin"].as<int>(), 0, 59);
  if (doc["ecoEndHour"].is<int>()) cfg.ecoEndHour = constrain(doc["ecoEndHour"].as<int>(), 0, 23);
  if (doc["ecoEndMin"].is<int>()) cfg.ecoEndMin = constrain(doc["ecoEndMin"].as<int>(), 0, 59);
  if (doc["ecoWeekendsOffPeak"].is<bool>()) cfg.ecoWeekendsOffPeak = doc["ecoWeekendsOffPeak"].as<bool>();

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
  if (doc["heaterDisabled"].is<bool>()) cfg.heaterDisabled = doc["heaterDisabled"].as<bool>();
  if (doc["timezone"].is<const char*>()) {
    strlcpy(cfg.timezone, doc["timezone"].as<const char*>(), sizeof(cfg.timezone));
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
  if (doc["weatherLocation"].is<const char*>()) {
    strlcpy(cfg.weatherLocation, doc["weatherLocation"].as<const char*>(), sizeof(cfg.weatherLocation));
  }
  if (doc["weatherLat"].is<float>() || doc["weatherLat"].is<int>()) {
    float lat = doc["weatherLat"].as<float>();
    if (lat >= -90.0f && lat <= 90.0f) cfg.weatherLat = lat;
  }
  if (doc["weatherLon"].is<float>() || doc["weatherLon"].is<int>()) {
    float lon = doc["weatherLon"].as<float>();
    if (lon >= -180.0f && lon <= 180.0f) cfg.weatherLon = lon;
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
  if (doc["latchedFaults"].is<int>()) {
    cfg.latchedFaults = static_cast<uint16_t>(doc["latchedFaults"].as<int>());
  }
  if (doc["manualPumpTimeoutMin"].is<int>()) {
    cfg.manualPumpTimeoutMin = constrain(doc["manualPumpTimeoutMin"].as<int>(), 0, 240);
  }
  if (doc["manualLightTimeoutMin"].is<int>()) {
    cfg.manualLightTimeoutMin = constrain(doc["manualLightTimeoutMin"].as<int>(), 0, 480);
  }

  JsonArray filters = doc["filterCycles"].as<JsonArray>();
  if (!filters.isNull()) {
    for (size_t i = 0; i < 2 && i < filters.size(); i++) {
      JsonObject fc = filters[i];
      if (fc["enabled"].is<bool>()) cfg.filterCycles[i].enabled = fc["enabled"].as<bool>();
      if (fc["startHour"].is<int>()) cfg.filterCycles[i].startHour = constrain(fc["startHour"].as<int>(), 0, 23);
      if (fc["startMinute"].is<int>()) cfg.filterCycles[i].startMinute = constrain(fc["startMinute"].as<int>(), 0, 59);
      if (fc["durationMin"].is<int>()) cfg.filterCycles[i].durationMin = constrain(fc["durationMin"].as<int>(), 5, 480);
    }
  }

  JsonArray peers = doc["espnowPeers"].as<JsonArray>();
  JsonArray peerNames = doc["espnowPeerNames"].as<JsonArray>();
  if (!peers.isNull()) {
    cfg.espnowPeerCount = 0;
    size_t idx = 0;
    for (JsonVariant v : peers) {
      if (cfg.espnowPeerCount >= MAX_ESPNOW_PEERS) break;
      if (v.is<const char*>()) {
        if (parseMacString(v.as<const char*>(), cfg.espnowPeers[cfg.espnowPeerCount])) {
          cfg.espnowPeerNames[cfg.espnowPeerCount][0] = '\0';
          if (!peerNames.isNull() && idx < peerNames.size() && peerNames[idx].is<const char*>()) {
            strlcpy(cfg.espnowPeerNames[cfg.espnowPeerCount], peerNames[idx].as<const char*>(), 20);
          }
          cfg.espnowPeerCount++;
        }
      }
      idx++;
    }
  }

  logMessage(LogLevel::INFO, "Config loaded (SSID: %s, Target: %.1f C)", cfg.ssid, cfg.targetTemp);
  return true;
}

bool storageSaveConfig(const AppConfig& cfg) {
  JsonDocument doc;
  doc["ssid"] = cfg.ssid;
  doc["password"] = cfg.password;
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
  doc["latchedFaults"] = cfg.latchedFaults;
  doc["manualPumpTimeoutMin"] = cfg.manualPumpTimeoutMin;
  doc["manualLightTimeoutMin"] = cfg.manualLightTimeoutMin;

  JsonArray filters = doc["filterCycles"].to<JsonArray>();
  for (size_t i = 0; i < 2; i++) {
    JsonObject fc = filters.add<JsonObject>();
    fc["enabled"] = cfg.filterCycles[i].enabled;
    fc["startHour"] = cfg.filterCycles[i].startHour;
    fc["startMinute"] = cfg.filterCycles[i].startMinute;
    fc["durationMin"] = cfg.filterCycles[i].durationMin;
  }

  JsonArray peers = doc["espnowPeers"].to<JsonArray>();
  JsonArray peerNames = doc["espnowPeerNames"].to<JsonArray>();
  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    char macBuf[18];
    formatMacString(cfg.espnowPeers[i], macBuf, sizeof(macBuf));
    peers.add(macBuf);
    peerNames.add(cfg.espnowPeerNames[i]);
  }

  File f = LittleFS.open(CONFIG_TMP_PATH, "w");
  if (!f) {
    logMessage(LogLevel::ERROR, "Failed to open temp config file for writing");
    return false;
  }
  size_t written = serializeJson(doc, f);
  f.close();

  if (written == 0) {
    LittleFS.remove(CONFIG_TMP_PATH);
    logMessage(LogLevel::ERROR, "Failed to serialize config JSON");
    return false;
  }

  LittleFS.remove(CONFIG_PATH);
  if (!LittleFS.rename(CONFIG_TMP_PATH, CONFIG_PATH)) {
    logMessage(LogLevel::ERROR, "Failed to atomically rename config file");
    return false;
  }
  return true;
}

bool storageFactoryReset(AppConfig& cfg) {
  LittleFS.remove(CONFIG_PATH);
  LittleFS.remove(CONFIG_TMP_PATH);
  storageLoadDefaults(cfg);
  return storageSaveConfig(cfg);
}
