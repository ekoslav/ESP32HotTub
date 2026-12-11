#include "ota.h"
#include "relays.h"
#include "logger.h"
#include <ArduinoOTA.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <WiFi.h>

static SystemState* s_statePtr = nullptr;

void otaInit(SystemState& state) {
  s_statePtr = &state;
  ArduinoOTA.setHostname(state.hostname);

  ArduinoOTA
    .onStart([]() {
      if (s_statePtr) {
        relaysAllOff(*s_statePtr);
      }
      String type = (ArduinoOTA.getCommand() == U_FLASH) ? "sketch" : "filesystem";
      logMessage(LogLevel::UPDATE, "ArduinoOTA start (%s) - all relays OFF", type.c_str());
    })
    .onEnd([]() {
      logMessage(LogLevel::UPDATE, "ArduinoOTA complete, rebooting...");
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      if (total > 0 && (progress % (total / 10 + 1) == 0)) {
        logMessage(LogLevel::UPDATE, "ArduinoOTA progress: %u%%", (progress * 100U) / total);
      }
    })
    .onError([](ota_error_t error) {
      logMessage(LogLevel::ERROR, "ArduinoOTA error: %u", static_cast<unsigned int>(error));
    });

  ArduinoOTA.begin();
  logMessage(LogLevel::INFO, "ArduinoOTA ready (%s.local)", state.hostname);
}

void otaUpdate() {
  ArduinoOTA.handle();
}

int otaCompareVersions(const String& remoteVer, const String& localVer) {
  String r = remoteVer;
  String l = localVer;
  r.trim();
  l.trim();
  if (r == l) return 0;
  if (r.startsWith("HTC_") && l.startsWith("HTC_") && r.length() >= 16 && l.length() >= 16) {
    String rs = r.substring(4, 16);
    String ls = l.substring(4, 16);
    if (rs > ls) return 1;
    if (rs < ls) return -1;
    return 0;
  }
  return (r > l) ? 1 : -1;
}

static String buildUrl(const char* base, const char* file) {
  String url(base ? base : "");
  if (!url.endsWith("/")) url += "/";
  url += file;
  return url;
}

String otaCheckRemoteVersion(const AppConfig& cfg) {
  if (WiFi.status() != WL_CONNECTED) {
    return "[ERROR]: WiFi not connected";
  }
  String url = buildUrl(cfg.otaBaseUrl, "htc_version.txt");
  logMessage(LogLevel::DEBUG, "Checking OTA version URL: %s", url.c_str());

  HTTPClient http;
  http.setTimeout(3000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(url)) {
    return "[ERROR]: Failed to initialize HTTP client";
  }
  int code = http.GET();
  if (code != 200) {
    http.end();
    return "[ERROR]: Failed to fetch version. HTTP code: " + String(code);
  }
  String latest = http.getString();
  latest.trim();
  http.end();

  int cmp = otaCompareVersions(latest, FIRMWARE_VERSION);
  if (cmp > 0) {
    return "[UPDATE]: Newer version available: " + latest + " (current: " + String(FIRMWARE_VERSION) + ")";
  } else if (cmp == 0) {
    return "[UPDATE]: Already up to date (" + String(FIRMWARE_VERSION) + ")";
  }
  return "[UPDATE]: Current firmware (" + String(FIRMWARE_VERSION) + ") is newer than remote (" + latest + ")";
}

bool otaStartRemoteUpgrade(const AppConfig& cfg, SystemState& state) {
  if (WiFi.status() != WL_CONNECTED) {
    logMessage(LogLevel::ERROR, "Remote OTA failed: WiFi not connected");
    return false;
  }

  // Cut all relays before flash write
  relaysAllOff(state);
  String url = buildUrl(cfg.otaBaseUrl, "htc_firmware.bin");
  logMessage(LogLevel::UPDATE, "Starting HTTP OTA from %s", url.c_str());

  NetworkClient client;
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(false);
  t_httpUpdate_return ret = httpUpdate.update(client, url);

  switch (ret) {
    case HTTP_UPDATE_FAILED:
      logMessage(LogLevel::ERROR, "HTTP OTA failed: %s", httpUpdate.getLastErrorString().c_str());
      return false;
    case HTTP_UPDATE_NO_UPDATES:
      logMessage(LogLevel::UPDATE, "No updates found");
      return false;
    case HTTP_UPDATE_OK:
      logMessage(LogLevel::UPDATE, "HTTP OTA successful, rebooting...");
      delay(200);
      ESP.restart();
      return true;
  }
  return false;
}

String otaHandleCliCommand(const char* cmd, const AppConfig& cfg, SystemState& state) {
  if (strcmp(cmd, "checkupdate") == 0) {
    return otaCheckRemoteVersion(cfg);
  }
  if (strcmp(cmd, "firmwareupgrade") == 0) {
    bool ok = otaStartRemoteUpgrade(cfg, state);
    return ok ? "[UPDATE]: Rebooting..." : "[ERROR]: Firmware upgrade failed (check logs)";
  }
  return "[ERROR]: Unknown OTA command";
}
