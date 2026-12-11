#include "protocol.h"
#include "logger.h"
#include "storage.h"
#include "sensors.h"
#include "relays.h"
#include "safety.h"
#include "heater_fsm.h"
#include "scheduler.h"
#include "network.h"
#include "buzzer.h"
#include "espnow_bridge.h"
#include <ArduinoJson.h>
#include <WiFi.h>

static String s_usbBuf;
static String s_uart2Buf;
static uint32_t s_lastBroadcastMs = 0;
static OtaCommandHook s_otaHook = nullptr;

// Track state changes for immediate event-driven [STATUS] broadcast
static HeaterState s_prevHeaterState = HeaterState::IDLE;
static uint16_t s_prevFaults = 0;
static bool s_prevP1Lo = false;
static bool s_prevP1Hi = false;
static bool s_prevP2 = false;
static bool s_prevP3 = false;
static bool s_prevLight = false;
static bool s_prevHeaterRed = false;
static bool s_prevFreezing = false;
static float s_prevTarget = 0.0f;
static bool s_prevEco = false;

void protocolInit() {
  s_usbBuf = "";
  s_uart2Buf = "";
  s_lastBroadcastMs = 0;
}

void protocolSetOtaHook(OtaCommandHook hook) {
  s_otaHook = hook;
}

static const char* pump1Str(const SystemState& state) {
  if (state.relayPump1Hi) return "high";
  if (state.relayPump1Lo) return "low";
  return "off";
}

static String resolveDeviceName(const AppConfig& cfg, const SystemState& state) {
  if (cfg.deviceName[0] != '\0') return String(cfg.deviceName);
  return String("Hot Tub ") + String(state.macStr + 12).substring(0, 2) + String(state.macStr + 15).substring(0, 2);
}

String protocolBuildStatusJson(const AppConfig& cfg, const SystemState& state) {
  JsonDocument doc;
  doc["datetime"] = networkGetIsoDateTime();
  doc["heater"] = (state.relayHeaterRed && state.relayHeaterBlack);
  doc["heaterState"] = heaterStateToString(state.heaterState);
  doc["heaterDisabled"] = cfg.heaterDisabled;
  doc["overheat"] = state.overheat;
  doc["freezing"] = state.freezing;
  doc["fault"] = safetyFaultToString(state.activeFaults);
  doc["lights"] = state.relayLight;
  doc["ct"] = serialized(String(state.sensors.avgTemp1, 2));
  doc["t2"] = serialized(String(state.sensors.avgTemp2, 2));
  doc["tt"] = serialized(String(cfg.targetTemp, 1));
  doc["effective_tt"] = serialized(String(state.effectiveTargetTemp, 1));
  doc["ecoEnabled"] = cfg.ecoEnabled;
  doc["ecoActive"] = state.ecoActiveNow;
  doc["touPeriod"] = schedulerTouToString(state.touPeriod);
  doc["wifimode"] = (state.wifiState == WifiState::AP_CAPTIVE_PORTAL) ? "AP" : "ST";
  doc["ssid"] = (state.wifiState == WifiState::AP_CAPTIVE_PORTAL) ? state.hostname : cfg.ssid;
  doc["ip"] = networkGetIpString(state);
  doc["channel"] = networkGetChannel();
  doc["sensordelta"] = serialized(String(state.sensors.delta, 2));
  doc["timestamp"] = state.uptimeMs;
  doc["pump1"] = pump1Str(state);
  doc["relay_pump1_lo"] = state.relayPump1Lo ? 1 : 0;
  doc["relay_pump1_hi"] = state.relayPump1Hi ? 1 : 0;
  doc["relay_pump2"] = state.relayPump2 ? 1 : 0;
  doc["relay_pump3"] = state.relayPump3 ? 1 : 0;
  doc["relay_light"] = state.relayLight ? 1 : 0;
  doc["relay_heater_red"] = state.relayHeaterRed ? 1 : 0;
  doc["relay_heater_black"] = state.relayHeaterBlack ? 1 : 0;
  doc["version"] = FIRMWARE_VERSION;
  doc["timezone"] = cfg.timezone;
  doc["MAC"] = state.macStr;

  String out;
  serializeJson(doc, out);
  return out;
}

String protocolBuildUiStatusJson(const AppConfig& cfg, const SystemState& state) {
  JsonDocument doc;
  doc["current_temp"] = String(state.sensors.avgTemp1, 1);
  doc["target_temp"] = String(cfg.targetTemp, 1);
  doc["effective_target"] = String(state.effectiveTargetTemp, 1);
  doc["temp2"] = String(state.sensors.avgTemp2, 1);
  doc["delta"] = String(state.sensors.delta, 1);
  doc["sensor1_valid"] = state.sensors.sensor1Valid;
  doc["sensor2_valid"] = state.sensors.sensor2Valid;
  doc["air_temp"] = String(state.airTemp, 1);
  doc["air_temp_valid"] = state.airTempValid;
  doc["power_w"] = static_cast<int>(lroundf(state.powerWatts));
  doc["amps_l1"] = String(state.ampsL1, 1);
  doc["amps_l2"] = String(state.ampsL2, 1);
  doc["power_mode"] = static_cast<int>(cfg.powerMode);
  doc["raw_mv1"] = state.sensors.rawMv1;
  doc["raw_mv2"] = state.sensors.rawMv2;
  doc["pump1"] = pump1Str(state);
  doc["pump2"] = state.relayPump2 ? "on" : "off";
  doc["pump3"] = state.relayPump3 ? "on" : "off";
  doc["lights"] = state.relayLight ? "on" : "off";
  doc["heaterStatus"] = heaterStateToString(state.heaterState);
  doc["heaterDisabled"] = cfg.heaterDisabled;
  doc["overheat"] = state.overheat;
  doc["freezing"] = state.freezing;
  doc["fault"] = safetyFaultToString(state.activeFaults);
  doc["ecoEnabled"] = cfg.ecoEnabled;
  doc["ecoActive"] = state.ecoActiveNow;
  doc["touPeriod"] = schedulerTouToString(state.touPeriod);
  doc["datetime"] = networkGetIsoDateTime();
  doc["uptimeSec"] = state.uptimeMs / 1000UL;
  doc["freeHeap"] = ESP.getFreeHeap();
  doc["rssi"] = (state.wifiState == WifiState::CONNECTED_STA) ? WiFi.RSSI() : 0;
  doc["ip"] = networkGetIpString(state);
  doc["hostname"] = state.hostname;
  doc["deviceName"] = resolveDeviceName(cfg, state);
  doc["wirelessCount"] = espNowGetOnlineCount(state.uptimeMs, cfg);
  doc["version"] = FIRMWARE_VERSION;
  doc["resetReason"] = static_cast<int>(state.resetReason);

  String out;
  serializeJson(doc, out);
  return out;
}

void protocolBroadcastStatusNow(const AppConfig& cfg, const SystemState& state) {
  String line = "[STATUS] " + protocolBuildStatusJson(cfg, state);
  logRawLine(line.c_str(), true);
  espNowBroadcastStatus(cfg, state);
}

static bool hasStateChanged(const AppConfig& cfg, const SystemState& state) {
  bool changed = (state.heaterState != s_prevHeaterState) ||
                 (state.activeFaults != s_prevFaults) ||
                 (state.relayPump1Lo != s_prevP1Lo) ||
                 (state.relayPump1Hi != s_prevP1Hi) ||
                 (state.relayPump2 != s_prevP2) ||
                 (state.relayPump3 != s_prevP3) ||
                 (state.relayLight != s_prevLight) ||
                 (state.relayHeaterRed != s_prevHeaterRed) ||
                 (state.freezing != s_prevFreezing) ||
                 (cfg.targetTemp != s_prevTarget) ||
                 (cfg.ecoEnabled != s_prevEco);
  if (changed) {
    s_prevHeaterState = state.heaterState;
    s_prevFaults = state.activeFaults;
    s_prevP1Lo = state.relayPump1Lo;
    s_prevP1Hi = state.relayPump1Hi;
    s_prevP2 = state.relayPump2;
    s_prevP3 = state.relayPump3;
    s_prevLight = state.relayLight;
    s_prevHeaterRed = state.relayHeaterRed;
    s_prevFreezing = state.freezing;
    s_prevTarget = cfg.targetTemp;
    s_prevEco = cfg.ecoEnabled;
  }
  return changed;
}

String protocolExecuteCommand(const String& rawLine, AppConfig& cfg, SystemState& state) {
  String line = rawLine;
  line.trim();
  if (line.isEmpty()) return "";

  int sp = line.indexOf(' ');
  String cmd = (sp >= 0) ? line.substring(0, sp) : line;
  String arg = (sp >= 0) ? line.substring(sp + 1) : "";
  cmd.toLowerCase();
  arg.trim();

  if (cmd == "help") {
    return "Commands: status, getconfig, settargettemperature <c>, pump1 <off|low|high|cycle>, "
           "pump2 <on|off|toggle>, pump3 <on|off|toggle>, lights <on|off|toggle>, "
           "disableheater <on|off>, ecomode <on|off>, clearfault, calibratesensor1 <c>, "
           "calibratesensor2 <c>, setwifiname <ssid>, setwifipassword <pwd>, connectwifi, "
           "settimezone <tz>, espnowadd <mac>, espnowdel <mac>, espnowlist, "
           "checkupdate, firmwareupgrade, simtemp <t1> <t2>|off, simfault <1|2|both|off>, reboot, factoryreset CONFIRM";
  }
  if (cmd == "status") {
    String json = "[STATUS] " + protocolBuildStatusJson(cfg, state);
    return json;
  }
  if (cmd == "getconfig") {
    JsonDocument doc;
    doc["ssid"] = cfg.ssid;
    doc["password"] = strlen(cfg.password) > 0 ? "********" : "";
    doc["targetTemp"] = cfg.targetTemp;
    doc["heatOnOffset"] = cfg.heatOnOffset;
    doc["heatOffOffset"] = cfg.heatOffOffset;
    doc["ecoEnabled"] = cfg.ecoEnabled;
    doc["ecoProfile"] = (cfg.ecoProfile == EcoProfile::ONTARIO_TOU) ? "ONTARIO_TOU" : "CUSTOM";
    doc["ecoTargetTemp"] = cfg.ecoTargetTemp;
    doc["sensor1Offset"] = cfg.sensor1Offset;
    doc["sensor2Offset"] = cfg.sensor2Offset;
    doc["heaterDisabled"] = cfg.heaterDisabled;
    doc["timezone"] = cfg.timezone;
    doc["otaBaseUrl"] = cfg.otaBaseUrl;
    doc["espnowPeers"] = cfg.espnowPeerCount;
    String out;
    serializeJson(doc, out);
    return out;
  }
  if (cmd == "settargettemperature") {
    float t = arg.toFloat();
    if (t >= TARGET_TEMP_MIN_C && t <= TARGET_TEMP_MAX_C) {
      cfg.targetTemp = t;
      storageSaveConfig(cfg);
      logMessage(LogLevel::INFO, "Target temperature updated: %.1f C", t);
      return "Target temperature updated: " + String(t, 1) + " C";
    }
    return "[ERROR]: Target temperature out of range (10.0 - 41.0 C)";
  }
  if (cmd == "pump1") {
    bool ok = true;
    if (arg == "off") ok = relaysSetManualPump1(Pump1Speed::OFF, state);
    else if (arg == "low") ok = relaysSetManualPump1(Pump1Speed::LOW_SPEED, state);
    else if (arg == "high") ok = relaysSetManualPump1(Pump1Speed::HIGH_SPEED, state);
    else if (arg == "cycle" || arg.isEmpty()) relaysCyclePump1(state);
    else return "[ERROR]: Usage: pump1 <off|low|high|cycle>";
    buzzerPlayClick();
    return ok ? "Pump 1 updated" : "[ERROR]: Cannot turn Pump 1 OFF while heater/safety active";
  }
  if (cmd == "pump2") {
    bool next = (arg == "on") ? true : (arg == "off" ? false : !state.demand.manualPump2);
    relaysSetManualPump2(next, state);
    buzzerPlayClick();
    return String("Pump 2 ") + (next ? "ON" : "OFF");
  }
  if (cmd == "pump3") {
    bool next = (arg == "on") ? true : (arg == "off" ? false : !state.demand.manualPump3);
    relaysSetManualPump3(next, state);
    buzzerPlayClick();
    return String("Pump 3 ") + (next ? "ON" : "OFF");
  }
  if (cmd == "lights") {
    bool next = (arg == "on") ? true : (arg == "off" ? false : !state.demand.manualLight);
    relaysSetManualLight(next, state);
    buzzerPlayClick();
    return String("Lights ") + (next ? "ON" : "OFF");
  }
  if (cmd == "disableheater") {
    if (arg == "on" || arg == "off") {
      heaterSetDisabled(arg == "on", cfg, state);
      return String("Heater ") + (cfg.heaterDisabled ? "DISABLED" : "ENABLED");
    }
    return "[ERROR]: Usage: disableheater <on|off>";
  }
  if (cmd == "ecomode") {
    if (arg == "on" || arg == "off") {
      cfg.ecoEnabled = (arg == "on");
      storageSaveConfig(cfg);
      return String("Eco mode ") + (cfg.ecoEnabled ? "ON" : "OFF");
    }
    return "[ERROR]: Usage: ecomode <on|off>";
  }
  if (cmd == "clearfault") {
    return safetyClearFaults(state, cfg) ? "Faults cleared" : "[ERROR]: Fault condition still active";
  }
  if (cmd == "calibratesensor1" || cmd == "calibratesensor2") {
    uint8_t idx = (cmd == "calibratesensor1") ? 1 : 2;
    float measured = arg.toFloat();
    if (sensorsCalibrate(idx, measured, cfg, state.sensors)) {
      storageSaveConfig(cfg);
      return "Sensor " + String(idx) + " calibrated";
    }
    return "[ERROR]: Sensor calibration failed (sensor invalid or out of range)";
  }
  if (cmd == "setwifiname") {
    strlcpy(cfg.ssid, arg.c_str(), sizeof(cfg.ssid));
    storageSaveConfig(cfg);
    return String("SSID updated: ") + cfg.ssid;
  }
  if (cmd == "setwifipassword") {
    strlcpy(cfg.password, arg.c_str(), sizeof(cfg.password));
    storageSaveConfig(cfg);
    return "WiFi password updated";
  }
  if (cmd == "connectwifi") {
    networkReconnect(cfg, state);
    return "Reconnecting WiFi...";
  }
  if (cmd == "settimezone") {
    if (!networkApplyTimezone(arg.c_str())) {
      return "[ERROR]: Unknown timezone";
    }
    strlcpy(cfg.timezone, arg.c_str(), sizeof(cfg.timezone));
    storageSaveConfig(cfg);
    return String("Timezone updated: ") + cfg.timezone;
  }
  if (cmd == "espnowadd") {
    uint8_t mac[6];
    if (!espNowParseMac(arg.c_str(), mac)) {
      return "[ERROR]: Invalid MAC format (use AA:BB:CC:DD:EE:FF)";
    }
    return espNowAddPeer(mac, cfg) ? "ESP-NOW peer added" : "[ERROR]: Peer table full";
  }
  if (cmd == "espnowdel") {
    uint8_t mac[6];
    if (!espNowParseMac(arg.c_str(), mac)) {
      return "[ERROR]: Invalid MAC format";
    }
    return espNowRemovePeer(mac, cfg) ? "ESP-NOW peer removed" : "[ERROR]: Peer not found";
  }
  if (cmd == "espnowlist") {
    String out = "Channel=" + String(networkGetChannel()) + " Peers(" + String(cfg.espnowPeerCount) + "): ";
    for (uint8_t i = 0; i < cfg.espnowPeerCount; i++) {
      if (i > 0) out += ", ";
      out += espNowFormatMac(cfg.espnowPeers[i]);
    }
    return out;
  }
  if (cmd == "checkupdate" || cmd == "firmwareupgrade") {
    if (s_otaHook) {
      return s_otaHook(cmd.c_str(), cfg, state);
    }
    return "[WARN]: OTA module not initialized yet";
  }
  if (cmd == "simtemp") {
    if (arg == "off") {
      sensorsSetSimulation(false, 0, 0, state.sensors);
      return "Temperature simulation OFF";
    }
    int sp2 = arg.indexOf(' ');
    if (sp2 > 0) {
      float t1 = arg.substring(0, sp2).toFloat();
      float t2 = arg.substring(sp2 + 1).toFloat();
      sensorsSetSimulation(true, t1, t2, state.sensors);
      return "Simulated T1=" + String(t1, 1) + " T2=" + String(t2, 1);
    }
    return "[ERROR]: Usage: simtemp <t1> <t2> | simtemp off";
  }
  if (cmd == "simfault") {
    if (arg == "1") sensorsSetFaultSimulation(true, false, state.sensors);
    else if (arg == "2") sensorsSetFaultSimulation(false, true, state.sensors);
    else if (arg == "both") sensorsSetFaultSimulation(true, true, state.sensors);
    else sensorsSetFaultSimulation(false, false, state.sensors);
    return "Fault simulation: " + arg;
  }
  if (cmd == "reboot") {
    relaysAllOff(state);
    logMessage(LogLevel::INFO, "Rebooting on command...");
    delay(50);
    ESP.restart();
    return "Rebooting...";
  }
  if (cmd == "factoryreset") {
    if (arg != "CONFIRM") {
      return "[WARN]: Send 'factoryreset CONFIRM' to erase all settings";
    }
    relaysAllOff(state);
    storageFactoryReset(cfg);
    logMessage(LogLevel::WARN, "Factory reset complete, rebooting...");
    delay(50);
    ESP.restart();
    return "Factory reset complete";
  }

  return "[Info]: Command not recognized: " + cmd;
}

static void pollUart(Stream& port, String& buf, AppConfig& cfg, SystemState& state) {
  while (port.available()) {
    char c = static_cast<char>(port.read());
    if (c == '\n') {
      String reply = protocolExecuteCommand(buf, cfg, state);
      if (!reply.isEmpty()) {
        port.println(reply);
      }
      buf = "";
    } else if (c != '\r' && buf.length() < 200) {
      buf += c;
    }
  }
}

void protocolUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state) {
  pollUart(Serial, s_usbBuf, cfg, state);
  pollUart(Serial2, s_uart2Buf, cfg, state);

  if (hasStateChanged(cfg, state) || (nowMs - s_lastBroadcastMs >= STATUS_BROADCAST_INTERVAL_MS)) {
    s_lastBroadcastMs = nowMs;
    protocolBroadcastStatusNow(cfg, state);
  }
}
