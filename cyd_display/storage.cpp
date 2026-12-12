#include "storage.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

static const char* CYD_CFG_PATH = "/cyd_config.json";

static bool parseMac(const char* s, uint8_t mac[6]) {
  if (!s) return false;
  int v[6];
  if (sscanf(s, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) mac[i] = static_cast<uint8_t>(v[i]);
  return true;
}

static void formatMac(const uint8_t mac[6], char* out, size_t len) {
  snprintf(out, len, "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool cydStorageInit() {
  return LittleFS.begin(true);
}

void cydStorageLoad(CydConfig& cfg) {
  cfg = CydConfig{};
  if (!LittleFS.exists(CYD_CFG_PATH)) return;

  File f = LittleFS.open(CYD_CFG_PATH, "r");
  if (!f) return;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) return;

  if (doc["displayName"].is<const char*>()) strlcpy(cfg.displayName, doc["displayName"].as<const char*>(), sizeof(cfg.displayName));
  if (doc["transport"].is<int>()) {
    int t = doc["transport"].as<int>();
    if (t >= 0 && t <= 2) cfg.transport = static_cast<TransportMode>(t);
  }
  if (doc["rotated180"].is<bool>()) cfg.rotated180 = doc["rotated180"].as<bool>();
  if (doc["brightness"].is<int>()) cfg.brightness = constrain(doc["brightness"].as<int>(), 10, 255);
  if (doc["autoBrightness"].is<bool>()) cfg.autoBrightness = doc["autoBrightness"].as<bool>();
  if (doc["nightSleepEnabled"].is<bool>()) cfg.nightSleepEnabled = doc["nightSleepEnabled"].as<bool>();
  if (doc["alarmAudioEnabled"].is<bool>()) cfg.alarmAudioEnabled = doc["alarmAudioEnabled"].as<bool>();
  if (doc["speakerVolume"].is<int>()) cfg.speakerVolume = constrain(doc["speakerVolume"].as<int>(), 0, 5);
  if (doc["nightTimeoutSec"].is<int>()) cfg.nightTimeoutSec = constrain(doc["nightTimeoutSec"].as<int>(), 10, 600);
  if (doc["nightStartHour"].is<int>()) cfg.nightStartHour = constrain(doc["nightStartHour"].as<int>(), 0, 23);
  if (doc["nightStartMin"].is<int>()) cfg.nightStartMin = constrain(doc["nightStartMin"].as<int>(), 0, 59);
  if (doc["dayStartHour"].is<int>()) cfg.dayStartHour = constrain(doc["dayStartHour"].as<int>(), 0, 23);
  if (doc["dayStartMin"].is<int>()) cfg.dayStartMin = constrain(doc["dayStartMin"].as<int>(), 0, 59);
  if (doc["ssid"].is<const char*>()) strlcpy(cfg.ssid, doc["ssid"].as<const char*>(), sizeof(cfg.ssid));
  if (doc["password"].is<const char*>()) strlcpy(cfg.password, doc["password"].as<const char*>(), sizeof(cfg.password));
  if (doc["controllerIp"].is<const char*>()) strlcpy(cfg.controllerIp, doc["controllerIp"].as<const char*>(), sizeof(cfg.controllerIp));
  if (doc["controllerMac"].is<const char*>()) parseMac(doc["controllerMac"].as<const char*>(), cfg.controllerMac);
  if (doc["espnowChannel"].is<int>()) cfg.espnowChannel = constrain(doc["espnowChannel"].as<int>(), 1, 13);
}

bool cydStorageSave(const CydConfig& cfg) {
  JsonDocument doc;
  doc["displayName"] = cfg.displayName;
  doc["transport"] = static_cast<int>(cfg.transport);
  doc["rotated180"] = cfg.rotated180;
  doc["brightness"] = cfg.brightness;
  doc["autoBrightness"] = cfg.autoBrightness;
  doc["nightSleepEnabled"] = cfg.nightSleepEnabled;
  doc["alarmAudioEnabled"] = cfg.alarmAudioEnabled;
  doc["speakerVolume"] = cfg.speakerVolume;
  doc["nightTimeoutSec"] = cfg.nightTimeoutSec;
  doc["nightStartHour"] = cfg.nightStartHour;
  doc["nightStartMin"] = cfg.nightStartMin;
  doc["dayStartHour"] = cfg.dayStartHour;
  doc["dayStartMin"] = cfg.dayStartMin;
  doc["ssid"] = cfg.ssid;
  doc["password"] = cfg.password;
  doc["controllerIp"] = cfg.controllerIp;
  char macBuf[18];
  formatMac(cfg.controllerMac, macBuf, sizeof(macBuf));
  doc["controllerMac"] = macBuf;
  doc["espnowChannel"] = cfg.espnowChannel;

  File f = LittleFS.open(CYD_CFG_PATH, "w");
  if (!f) return false;
  size_t n = serializeJson(doc, f);
  f.close();
  return n > 0;
}
