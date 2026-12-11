#include "history_weather.h"
#include "logger.h"
#include "storage.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <time.h>

static constexpr size_t HISTORY_MAX_POINTS = 192;  // 48h * 4 (15-min buckets)
static constexpr uint32_t HISTORY_BUCKET_MS = 15UL * 60UL * 1000UL;
static constexpr uint32_t WEATHER_POLL_MS = 15UL * 60UL * 1000UL;
static constexpr uint32_t HISTORY_FILE_MAGIC = 0x48544833;  // "HTH3"
static constexpr const char* HISTORY_FILE_PATH = "/history.bin";

struct HistoryPoint {
  uint32_t epochSec;
  int16_t waterTempX10;  // INT16_MIN = invalid
  int16_t airTempX10;    // INT16_MIN = invalid
  uint8_t tou;           // TouPeriod: 0=UNKNOWN, 1=OFF_PEAK, 2=MID_PEAK, 3=ON_PEAK
  uint16_t powerWatts;   // 15-min average Watts
  uint8_t reserved;
};

struct HistoryFileHeader {
  uint32_t magic;
  uint16_t count;
  uint16_t head;
};

static HistoryPoint s_points[HISTORY_MAX_POINTS];
static uint16_t s_count = 0;
static uint16_t s_head = 0;  // Next write index

// 15-min water temperature accumulator
static uint32_t s_lastSampleMs = 0;
static uint32_t s_bucketStartMs = 0;
static double s_waterSum = 0.0;
static uint32_t s_waterCount = 0;
static double s_powerSum = 0.0;
static uint32_t s_powerCount = 0;
static bool s_bootPointRecorded = false;

// Background weather task state
static portMUX_TYPE s_weatherMux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_weatherTaskHandle = nullptr;
static char s_reqLocation[64] = "L6W 1R6";
static float s_reqLat = 43.6746f;
static float s_reqLon = -79.7240f;
static volatile bool s_wantFetch = false;
static volatile bool s_wantGeocode = false;

static float s_latestAirTemp = 0.0f;
static bool s_latestAirValid = false;
static bool s_airUpdated = false;
static float s_resolvedLat = 43.6746f;
static float s_resolvedLon = -79.7240f;
static bool s_coordsUpdated = false;

static void historyLoadFromFs() {
  if (!LittleFS.exists(HISTORY_FILE_PATH)) return;
  File f = LittleFS.open(HISTORY_FILE_PATH, "r");
  if (!f) return;
  HistoryFileHeader hdr = {};
  if (f.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) == sizeof(hdr) &&
      hdr.magic == HISTORY_FILE_MAGIC &&
      hdr.count <= HISTORY_MAX_POINTS &&
      hdr.head < HISTORY_MAX_POINTS) {
    size_t bytes = sizeof(s_points);
    if (f.read(reinterpret_cast<uint8_t*>(s_points), bytes) == bytes) {
      s_count = hdr.count;
      s_head = hdr.head;
    }
  }
  f.close();
}

static void historySaveToFs() {
  File f = LittleFS.open(HISTORY_FILE_PATH, "w");
  if (!f) return;
  HistoryFileHeader hdr;
  hdr.magic = HISTORY_FILE_MAGIC;
  hdr.count = s_count;
  hdr.head = s_head;
  f.write(reinterpret_cast<const uint8_t*>(&hdr), sizeof(hdr));
  f.write(reinterpret_cast<const uint8_t*>(s_points), sizeof(s_points));
  f.close();
}

static void historyPushPoint(uint32_t epochSec, int16_t waterX10, int16_t airX10, uint8_t tou, uint16_t powerW) {
  s_points[s_head].epochSec = epochSec;
  s_points[s_head].waterTempX10 = waterX10;
  s_points[s_head].airTempX10 = airX10;
  s_points[s_head].tou = tou;
  s_points[s_head].powerWatts = powerW;
  s_head = (s_head + 1) % HISTORY_MAX_POINTS;
  if (s_count < HISTORY_MAX_POINTS) s_count++;
  historySaveToFs();
}

static uint32_t currentEpochOrUptime(uint32_t nowMs) {
  time_t t = time(nullptr);
  if (t > 1700000000) return static_cast<uint32_t>(t);
  return nowMs / 1000UL;
}

static bool extractCanadianFsa(const char* loc, char fsaOut[4]) {
  if (!loc) return false;
  while (*loc == ' ') loc++;
  if (strlen(loc) < 3) return false;
  char c0 = toupper(static_cast<unsigned char>(loc[0]));
  char c1 = loc[1];
  char c2 = toupper(static_cast<unsigned char>(loc[2]));
  if (c0 >= 'A' && c0 <= 'Z' && c1 >= '0' && c1 <= '9' && c2 >= 'A' && c2 <= 'Z') {
    fsaOut[0] = c0;
    fsaOut[1] = c1;
    fsaOut[2] = c2;
    fsaOut[3] = '\0';
    return true;
  }
  return false;
}

static String urlEncodeBasic(const char* s) {
  String out;
  for (size_t i = 0; s[i]; i++) {
    char c = s[i];
    if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.') {
      out += c;
    } else if (c == ' ') {
      out += "%20";
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned char>(c));
      out += buf;
    }
  }
  return out;
}

static bool fetchHttpsJson(const String& url, JsonDocument& doc) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setReuse(false);
  http.setConnectTimeout(4000);
  http.setTimeout(5000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    String body = http.getString();
    ok = (deserializeJson(doc, body) == DeserializationError::Ok);
  }
  http.end();
  return ok;
}

static bool geocodeLocation(const char* loc, float& latOut, float& lonOut) {
  char fsa[4];
  if (extractCanadianFsa(loc, fsa)) {
    JsonDocument doc;
    String url = String("https://api.zippopotam.us/ca/") + fsa;
    if (fetchHttpsJson(url, doc)) {
      JsonArray places = doc["places"].as<JsonArray>();
      if (!places.isNull() && places.size() > 0) {
        const char* latStr = places[0]["latitude"].as<const char*>();
        const char* lonStr = places[0]["longitude"].as<const char*>();
        if (latStr && lonStr) {
          latOut = atof(latStr);
          lonOut = atof(lonStr);
          return true;
        }
      }
    }
  }

  JsonDocument doc;
  String url = String("https://geocoding-api.open-meteo.com/v1/search?name=") +
               urlEncodeBasic(loc) + "&count=1&format=json";
  if (fetchHttpsJson(url, doc)) {
    JsonArray results = doc["results"].as<JsonArray>();
    if (!results.isNull() && results.size() > 0) {
      if (results[0]["latitude"].is<float>() && results[0]["longitude"].is<float>()) {
        latOut = results[0]["latitude"].as<float>();
        lonOut = results[0]["longitude"].as<float>();
        return true;
      }
    }
  }
  return false;
}

static void weatherWorkerTask(void* arg) {
  (void)arg;
  uint32_t lastPollMs = 0;
  bool initialDone = false;

  for (;;) {
    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    uint32_t nowMs = millis();

    bool doFetch = s_wantFetch;
    bool doGeo = s_wantGeocode;
    if (wifiOk && !initialDone && nowMs >= 8000) {
      doFetch = true;
      initialDone = true;
    } else if (wifiOk && (nowMs - lastPollMs >= WEATHER_POLL_MS)) {
      doFetch = true;
    }

    if (wifiOk && doFetch) {
      s_wantFetch = false;
      s_wantGeocode = false;
      lastPollMs = nowMs;

      char loc[64];
      float lat = 0.0f, lon = 0.0f;
      portENTER_CRITICAL(&s_weatherMux);
      strlcpy(loc, s_reqLocation, sizeof(loc));
      lat = s_reqLat;
      lon = s_reqLon;
      portEXIT_CRITICAL(&s_weatherMux);

      if (doGeo && loc[0] != '\0') {
        float newLat = lat, newLon = lon;
        if (geocodeLocation(loc, newLat, newLon)) {
          lat = newLat;
          lon = newLon;
          portENTER_CRITICAL(&s_weatherMux);
          s_resolvedLat = lat;
          s_resolvedLon = lon;
          s_coordsUpdated = true;
          portEXIT_CRITICAL(&s_weatherMux);
        }
      }

      char url[160];
      snprintf(url, sizeof(url),
               "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m",
               lat, lon);
      JsonDocument doc;
      if (fetchHttpsJson(String(url), doc)) {
        if (doc["current"]["temperature_2m"].is<float>() || doc["current"]["temperature_2m"].is<int>()) {
          float air = doc["current"]["temperature_2m"].as<float>();
          portENTER_CRITICAL(&s_weatherMux);
          s_latestAirTemp = air;
          s_latestAirValid = true;
          s_airUpdated = true;
          portEXIT_CRITICAL(&s_weatherMux);
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

void historyWeatherInit(const AppConfig& cfg) {
  historyLoadFromFs();
  portENTER_CRITICAL(&s_weatherMux);
  strlcpy(s_reqLocation, cfg.weatherLocation, sizeof(s_reqLocation));
  s_reqLat = cfg.weatherLat;
  s_reqLon = cfg.weatherLon;
  portEXIT_CRITICAL(&s_weatherMux);

  if (!s_weatherTaskHandle) {
    xTaskCreatePinnedToCore(weatherWorkerTask, "mc_weather", 8192, nullptr, 1, &s_weatherTaskHandle, 0);
  }
}

void historyWeatherTriggerRefresh(const AppConfig& cfg, bool geocodeFirst) {
  portENTER_CRITICAL(&s_weatherMux);
  strlcpy(s_reqLocation, cfg.weatherLocation, sizeof(s_reqLocation));
  s_reqLat = cfg.weatherLat;
  s_reqLon = cfg.weatherLon;
  portEXIT_CRITICAL(&s_weatherMux);
  if (geocodeFirst) s_wantGeocode = true;
  s_wantFetch = true;
}

void historyWeatherUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state) {
  // Apply any resolved coordinates or air temperature from background task
  bool saveCfg = false;
  portENTER_CRITICAL(&s_weatherMux);
  if (s_coordsUpdated) {
    s_coordsUpdated = false;
    cfg.weatherLat = s_resolvedLat;
    cfg.weatherLon = s_resolvedLon;
    saveCfg = true;
  }
  if (s_airUpdated) {
    s_airUpdated = false;
    state.airTemp = s_latestAirTemp;
    state.airTempValid = s_latestAirValid;
    state.airTempUpdatedMs = nowMs;
  }
  portEXIT_CRITICAL(&s_weatherMux);

  if (saveCfg) {
    storageSaveConfig(cfg);
    logMessage(LogLevel::INFO, "Weather location '%s' resolved to %.4f, %.4f",
               cfg.weatherLocation, cfg.weatherLat, cfg.weatherLon);
  }

  // Sample water temp & power every 1 second for 15-minute average
  if (nowMs - s_lastSampleMs >= 1000) {
    s_lastSampleMs = nowMs;
    if (state.sensors.sensor1Valid) {
      s_waterSum += state.sensors.avgTemp1;
      s_waterCount++;
    }
    s_powerSum += state.powerWatts;
    s_powerCount++;
  }

  if (s_bucketStartMs == 0) {
    s_bucketStartMs = nowMs;
  }

  // Record an initial point 30s after boot if history is empty
  if (!s_bootPointRecorded && s_count == 0 && nowMs >= 30000 && s_waterCount > 0) {
    s_bootPointRecorded = true;
    int16_t wX10 = static_cast<int16_t>(lroundf(static_cast<float>(s_waterSum / s_waterCount) * 10.0f));
    int16_t aX10 = state.airTempValid ? static_cast<int16_t>(lroundf(state.airTemp * 10.0f)) : INT16_MIN;
    uint16_t pW = (s_powerCount > 0) ? static_cast<uint16_t>(constrain(lround(s_powerSum / s_powerCount), 0L, 65535L)) : 0;
    historyPushPoint(currentEpochOrUptime(nowMs), wX10, aX10, static_cast<uint8_t>(state.touPeriod), pW);
  }

  // Close 15-minute averaging bucket
  if (nowMs - s_bucketStartMs >= HISTORY_BUCKET_MS) {
    s_bucketStartMs = nowMs;
    int16_t wX10 = (s_waterCount > 0)
                     ? static_cast<int16_t>(lroundf(static_cast<float>(s_waterSum / s_waterCount) * 10.0f))
                     : INT16_MIN;
    int16_t aX10 = state.airTempValid ? static_cast<int16_t>(lroundf(state.airTemp * 10.0f)) : INT16_MIN;
    uint16_t pW = (s_powerCount > 0) ? static_cast<uint16_t>(constrain(lround(s_powerSum / s_powerCount), 0L, 65535L)) : 0;
    s_waterSum = 0.0;
    s_waterCount = 0;
    s_powerSum = 0.0;
    s_powerCount = 0;
    historyPushPoint(currentEpochOrUptime(nowMs), wX10, aX10, static_cast<uint8_t>(state.touPeriod), pW);
  }
}

String historyBuildJson(const AppConfig& cfg, const SystemState& state) {
  String out;
  out.reserve(512 + s_count * 28);
  out += "{\"location\":\"";
  out += cfg.weatherLocation;
  out += "\",\"lat\":";
  out += String(cfg.weatherLat, 4);
  out += ",\"lon\":";
  out += String(cfg.weatherLon, 4);
  out += ",\"airTemp\":";
  out += state.airTempValid ? String(state.airTemp, 1) : "null";
  out += ",\"airValid\":";
  out += state.airTempValid ? "true" : "false";
  out += ",\"powerMode\":";
  out += String(static_cast<int>(cfg.powerMode));
  out += ",\"powerW\":";
  out += String(static_cast<int>(lroundf(state.powerWatts)));
  out += ",\"nowEpoch\":";
  out += String(currentEpochOrUptime(millis()));
  out += ",\"points\":[";

  uint16_t start = (s_count < HISTORY_MAX_POINTS) ? 0 : s_head;
  for (uint16_t i = 0; i < s_count; i++) {
    uint16_t idx = (start + i) % HISTORY_MAX_POINTS;
    const HistoryPoint& p = s_points[idx];
    if (i > 0) out += ",";
    out += "{\"t\":";
    out += String(p.epochSec);
    out += ",\"w\":";
    if (p.waterTempX10 == INT16_MIN) out += "null";
    else out += String(p.waterTempX10 / 10.0f, 1);
    out += ",\"a\":";
    if (p.airTempX10 == INT16_MIN) out += "null";
    else out += String(p.airTempX10 / 10.0f, 1);
    out += ",\"r\":";
    out += String(p.tou);
    out += ",\"p\":";
    out += String(p.powerWatts);
    out += "}";
  }

  // Append live in-progress point so graph always reaches "now"
  if (s_waterCount > 0 || state.airTempValid) {
    if (s_count > 0) out += ",";
    out += "{\"t\":";
    out += String(currentEpochOrUptime(millis()));
    out += ",\"w\":";
    if (s_waterCount > 0) out += String(static_cast<float>(s_waterSum / s_waterCount), 1);
    else if (state.sensors.sensor1Valid) out += String(state.sensors.avgTemp1, 1);
    else out += "null";
    out += ",\"a\":";
    out += state.airTempValid ? String(state.airTemp, 1) : "null";
    out += ",\"r\":";
    out += String(static_cast<uint8_t>(state.touPeriod));
    out += ",\"p\":";
    uint16_t liveP = (s_powerCount > 0) ? static_cast<uint16_t>(constrain(lround(s_powerSum / s_powerCount), 0L, 65535L))
                                        : static_cast<uint16_t>(constrain(lroundf(state.powerWatts), 0L, 65535L));
    out += String(liveP);
    out += "}";
  }

  out += "]}";
  return out;
}
