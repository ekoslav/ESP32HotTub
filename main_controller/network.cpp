#include "network.h"
#include "buzzer.h"
#include "logger.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <time.h>

static DNSServer s_dnsServer;
static bool s_dnsRunning = false;
static bool s_mdnsStarted = false;
static bool s_ntpConfigured = false;
static uint32_t s_staAttemptStartMs = 0;
static uint32_t s_lastApRetryMs = 0;
static uint32_t s_lastNtpCheckMs = 0;

struct TzMapping {
  const char* iana;
  const char* posix;
};

static const TzMapping TZ_TABLE[] = {
  {"America/St_Johns",    "NST3:30NDT,M3.2.0/2,M11.1.0/2"},
  {"America/Halifax",     "AST4ADT,M3.2.0,M11.1.0"},
  {"America/Moncton",     "AST4ADT,M3.2.0,M11.1.0"},
  {"America/Glace_Bay",   "AST4ADT,M3.2.0,M11.1.0"},
  {"America/Toronto",     "EST5EDT,M3.2.0,M11.1.0"},
  {"America/Ottawa",      "EST5EDT,M3.2.0,M11.1.0"},
  {"America/Thunder_Bay", "EST5EDT,M3.2.0,M11.1.0"},
  {"America/Nipigon",     "EST5EDT,M3.2.0,M11.1.0"},
  {"America/Winnipeg",    "CST6CDT,M3.2.0,M11.1.0"},
  {"America/Regina",      "CST6"},
  {"America/Edmonton",    "MST7MDT,M3.2.0,M11.1.0"},
  {"America/Yellowknife", "MST7MDT,M3.2.0,M11.1.0"},
  {"America/Vancouver",   "PST8PDT,M3.2.0,M11.1.0"},
  {"America/Whitehorse",  "MST7"},
  {"UTC",                 "UTC0"}
};

static const char* lookupPosixTz(const char* ianaTz) {
  if (!ianaTz) return nullptr;
  for (const auto& entry : TZ_TABLE) {
    if (strcmp(entry.iana, ianaTz) == 0) {
      return entry.posix;
    }
  }
  return nullptr;
}

static void startSoftAp(SystemState& state) {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(state.hostname, DEFAULT_AP_PASSWORD);
  delay(50);
  if (!s_dnsRunning) {
    s_dnsServer.start(53, "*", WiFi.softAPIP());
    s_dnsRunning = true;
  }
  state.wifiState = WifiState::AP_CAPTIVE_PORTAL;
  s_lastApRetryMs = millis();
  buzzerPlayApMode();
  logMessage(LogLevel::WARN, "AP mode active: SSID=%s PWD=%s IP=%s",
             state.hostname, DEFAULT_AP_PASSWORD, WiFi.softAPIP().toString().c_str());
}

static void stopSoftAp() {
  if (s_dnsRunning) {
    s_dnsServer.stop();
    s_dnsRunning = false;
  }
  WiFi.softAPdisconnect(true);
}

static void startMdns(const SystemState& state) {
  if (s_mdnsStarted) return;
  if (MDNS.begin(state.hostname)) {
    MDNS.addService("http", "tcp", 80);
    s_mdnsStarted = true;
    logMessage(LogLevel::INFO, "mDNS started: http://%s.local", state.hostname);
  }
}

void networkInit(const AppConfig& cfg, SystemState& state) {
  esp_read_mac(state.mac, ESP_MAC_WIFI_STA);
  snprintf(state.macStr, sizeof(state.macStr),
           "%02X:%02X:%02X:%02X:%02X:%02X",
           state.mac[0], state.mac[1], state.mac[2],
           state.mac[3], state.mac[4], state.mac[5]);
  snprintf(state.hostname, sizeof(state.hostname),
           "HotTub_%02X%02X", state.mac[4], state.mac[5]);
  logMessage(LogLevel::DEBUG, "MAC Address: %s (Hostname: %s)", state.macStr, state.hostname);

  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  networkReconnect(cfg, state);
}

void networkReconnect(const AppConfig& cfg, SystemState& state) {
  s_ntpConfigured = false;
  state.ntpSynced = false;

  if (strlen(cfg.ssid) == 0) {
    logMessage(LogLevel::INFO, "No WiFi SSID configured, starting SoftAP captive portal");
    startSoftAp(state);
    return;
  }

  stopSoftAp();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(state.hostname);
  WiFi.begin(cfg.ssid, cfg.password);
  state.wifiState = WifiState::CONNECTING_STA;
  s_staAttemptStartMs = millis();
  logMessage(LogLevel::INFO, "Connecting to WiFi: \"%s\" (non-blocking)", cfg.ssid);
}

void networkUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state) {
  if (s_dnsRunning) {
    s_dnsServer.processNextRequest();
  }

  wl_status_t st = WiFi.status();

  switch (state.wifiState) {
    case WifiState::DISCONNECTED:
      break;

    case WifiState::CONNECTING_STA:
      if (st == WL_CONNECTED) {
        state.wifiState = WifiState::CONNECTED_STA;
        buzzerPlayWifiOk();
        logMessage(LogLevel::INFO, "WiFi connected! IP: %s RSSI: %d dBm",
                   WiFi.localIP().toString().c_str(), WiFi.RSSI());
        startMdns(state);
        networkApplyTimezone(cfg.timezone);
        s_ntpConfigured = true;
      } else if (nowMs - s_staAttemptStartMs >= WIFI_CONNECT_TIMEOUT_MS) {
        logMessage(LogLevel::WARN, "WiFi STA timeout after 30s, falling back to SoftAP");
        startSoftAp(state);
      }
      break;

    case WifiState::CONNECTED_STA:
      if (st != WL_CONNECTED) {
        logMessage(LogLevel::WARN, "WiFi connection lost, reconnecting...");
        state.ntpSynced = false;
        s_ntpConfigured = false;
        WiFi.reconnect();
        state.wifiState = WifiState::CONNECTING_STA;
        s_staAttemptStartMs = nowMs;
      } else if (!state.ntpSynced && (nowMs - s_lastNtpCheckMs >= 1000)) {
        s_lastNtpCheckMs = nowMs;
        time_t now = time(nullptr);
        struct tm timeinfo = {};
        if (localtime_r(&now, &timeinfo) && timeinfo.tm_year >= 120) {
          state.ntpSynced = true;
          logMessage(LogLevel::INFO, "NTP time synced: %s (%s)",
                     networkGetIsoDateTime().c_str(), cfg.timezone);
        }
      }
      break;

    case WifiState::AP_CAPTIVE_PORTAL:
      if (strlen(cfg.ssid) > 0 && (nowMs - s_lastApRetryMs >= WIFI_RETRY_INTERVAL_MS)) {
        s_lastApRetryMs = nowMs;
        logMessage(LogLevel::INFO, "Background STA retry for \"%s\"", cfg.ssid);
        WiFi.setHostname(state.hostname);
        WiFi.begin(cfg.ssid, cfg.password);
      }
      if (strlen(cfg.ssid) > 0 && st == WL_CONNECTED) {
        stopSoftAp();
        WiFi.mode(WIFI_STA);
        state.wifiState = WifiState::CONNECTED_STA;
        buzzerPlayWifiOk();
        logMessage(LogLevel::INFO, "Background STA connected! IP: %s",
                   WiFi.localIP().toString().c_str());
        startMdns(state);
        networkApplyTimezone(cfg.timezone);
        s_ntpConfigured = true;
      }
      break;
  }
}

bool networkApplyTimezone(const char* ianaTz) {
  const char* posix = lookupPosixTz(ianaTz);
  if (!posix) {
    logMessage(LogLevel::WARN, "Unknown timezone '%s', defaulting to UTC", ianaTz ? ianaTz : "");
    configTzTime("UTC0", "pool.ntp.org", "time.nist.gov");
    return false;
  }
  configTzTime(posix, "pool.ntp.org", "time.nist.gov");
  return true;
}

String networkGetIsoDateTime() {
  time_t now = time(nullptr);
  struct tm timeinfo = {};
  if (!localtime_r(&now, &timeinfo) || timeinfo.tm_year < 120) {
    return "1970-01-01T00:00:00";
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d",
           timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
           timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
  return String(buf);
}

const char* networkGetMacString(const SystemState& state) {
  return state.macStr;
}

const char* networkGetHostname(const SystemState& state) {
  return state.hostname;
}

String networkGetIpString(const SystemState& state) {
  if (state.wifiState == WifiState::CONNECTED_STA) {
    return WiFi.localIP().toString();
  }
  if (state.wifiState == WifiState::AP_CAPTIVE_PORTAL) {
    return WiFi.softAPIP().toString();
  }
  return "0.0.0.0";
}

uint8_t networkGetChannel() {
  uint8_t primary = 1;
  wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
  esp_wifi_get_channel(&primary, &second);
  return primary;
}
