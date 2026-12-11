#pragma once

#include <Arduino.h>
#include <esp_system.h>
#include "config.h"

enum class Pump1Speed : uint8_t {
  OFF = 0,
  LOW_SPEED = 1,
  HIGH_SPEED = 2
};

enum class Pump1Transition : uint8_t {
  STEADY = 0,
  DEADTIME_TO_LOW = 1,
  DEADTIME_TO_HIGH = 2
};

enum class HeaterState : uint8_t {
  IDLE = 0,
  STATE_DISABLED = 1,
  PRE_PURGE = 2,
  HEATING = 3,
  COOLDOWN = 4,
  FAULT_LOCKOUT = 5
};

enum class WifiState : uint8_t {
  DISCONNECTED = 0,
  CONNECTING_STA = 1,
  CONNECTED_STA = 2,
  AP_CAPTIVE_PORTAL = 3
};

enum class LogLevel : uint8_t {
  DEBUG = 0,
  INFO = 1,
  WARN = 2,
  ERROR = 3,
  EMERGENCY = 4,
  UPDATE = 5
};

enum class EcoProfile : uint8_t {
  CUSTOM = 0,
  ONTARIO_TOU = 1
};

enum class TouPeriod : uint8_t {
  UNKNOWN = 0,
  OFF_PEAK = 1,
  MID_PEAK = 2,
  ON_PEAK = 3
};

enum class PowerMode : uint8_t {
  ESTIMATE = 0,
  MEASURED_CT = 1
};

namespace FaultMask {
  constexpr uint16_t NONE            = 0x0000;
  constexpr uint16_t SENSOR1_FAULT   = 0x0001;
  constexpr uint16_t SENSOR2_FAULT   = 0x0002;
  constexpr uint16_t WATER_OVERHEAT  = 0x0004;
  constexpr uint16_t OUTLET_HILIMIT  = 0x0008;
  constexpr uint16_t LOW_FLOW_DELTA  = 0x0010;
  constexpr uint16_t RELAY_INTERLOCK = 0x0020;
}

struct FilterWindow {
  bool enabled = false;
  uint8_t startHour = 8;
  uint8_t startMinute = 0;
  uint16_t durationMin = 60;
};

struct AppConfig {
  char ssid[33] = "";
  char password[65] = "";
  char deviceName[40] = "";
  float targetTemp = TARGET_TEMP_DEFAULT_C;
  float heatOnOffset = HEAT_ON_OFFSET_DEFAULT_C;
  float heatOffOffset = HEAT_OFF_OFFSET_DEFAULT_C;

  bool ecoEnabled = false;
  EcoProfile ecoProfile = EcoProfile::ONTARIO_TOU;
  bool ecoHeatOnMidPeak = false;
  float ecoTargetTemp = 32.0f;
  uint8_t ecoStartHour = 19;
  uint8_t ecoStartMin = 0;
  uint8_t ecoEndHour = 7;
  uint8_t ecoEndMin = 0;
  bool ecoWeekendsOffPeak = true;

  float sensor1Offset = 0.0f;
  float sensor2Offset = 0.0f;
  uint32_t pullupOhms = NTC_SERIES_RESISTOR_OHM;
  uint32_t sensor1R25Ohms = NTC_NOMINAL_RESISTANCE_OHM;
  uint32_t sensor2R25Ohms = NTC_NOMINAL_RESISTANCE_OHM;
  bool heaterDisabled = false;
  char timezone[48] = DEFAULT_TIMEZONE;
  char otaBaseUrl[128] = DEFAULT_OTA_BASE_URL;
  char syslogServer[64] = "";
  uint16_t syslogPort = 514;
  char syslogPrefix[32] = "HotTub";
  char weatherLocation[64] = "L6W 1R6";
  float weatherLat = 43.6746f;
  float weatherLon = -79.7240f;
  PowerMode powerMode = PowerMode::ESTIMATE;
  uint16_t heaterWatts = 4000;
  uint16_t pump1LowWatts = 250;
  uint16_t pump1HighWatts = 1500;
  uint16_t pump2Watts = 1500;
  uint16_t pump3Watts = 1200;
  uint16_t lightWatts = 20;
  uint16_t idleWatts = 15;
  float ctAmpsPerVolt = 50.0f;  // SCT-013-050 = 50A / 1Vrms
  float lineVoltage = 120.0f;   // Per leg to Neutral (240V split-phase = 120V * (I1 + I2))
  uint16_t latchedFaults = FaultMask::NONE;

  FilterWindow filterCycles[2];
  uint16_t manualPumpTimeoutMin = 30;
  uint16_t manualLightTimeoutMin = 60;

  uint8_t espnowPeers[MAX_ESPNOW_PEERS][6] = {};
  char espnowPeerNames[MAX_ESPNOW_PEERS][20] = {};
  uint8_t espnowPeerCount = 0;
};

struct SensorData {
  uint32_t rawMv1 = 0;
  uint32_t rawMv2 = 0;
  float instTemp1 = 0.0f;
  float instTemp2 = 0.0f;
  float avgTemp1 = 0.0f;
  float avgTemp2 = 0.0f;
  float delta = 0.0f;
  bool sensor1Valid = false;
  bool sensor2Valid = false;

  // Bench simulation mode (RAM-only, cleared on reboot)
  bool simTempEnabled = false;
  float simTemp1 = 25.0f;
  float simTemp2 = 25.0f;
  bool simFault1 = false;
  bool simFault2 = false;
};

struct RelayDemand {
  Pump1Speed manualPump1 = Pump1Speed::OFF;
  bool autoHeaterPump1 = false;
  bool autoFreezePump1 = false;
  bool autoOverheatPump1 = false;
  bool autoFilterPump1 = false;
  bool autoPollPump1 = false;

  bool manualPump2 = false;
  bool autoFreezePump2 = false;
  bool autoPollPump2 = false;
  bool manualPump3 = false;
  bool autoFreezePump3 = false;
  bool autoPollPump3 = false;

  bool manualLight = false;
  bool overheatLightBlink = false;

  bool heaterEnergize = false;
};

struct SystemState {
  SensorData sensors;
  RelayDemand demand;

  // Actual physical relay outputs
  bool relayPump1Lo = false;
  bool relayPump1Hi = false;
  bool relayPump2 = false;
  bool relayPump3 = false;
  bool relayLight = false;
  bool relayHeaterRed = false;
  bool relayHeaterBlack = false;

  HeaterState heaterState = HeaterState::IDLE;
  uint16_t activeFaults = FaultMask::NONE;
  bool freezing = false;
  bool overheat = false;
  bool ecoActiveNow = false;
  TouPeriod touPeriod = TouPeriod::UNKNOWN;
  float effectiveTargetTemp = TARGET_TEMP_DEFAULT_C;

  WifiState wifiState = WifiState::DISCONNECTED;
  bool ntpSynced = false;
  float airTemp = 0.0f;
  bool airTempValid = false;
  uint32_t airTempUpdatedMs = 0;
  float powerWatts = 0.0f;
  float ampsL1 = 0.0f;
  float ampsL2 = 0.0f;
  uint8_t mac[6] = {};
  char macStr[18] = "00:00:00:00:00:00";
  char hostname[20] = "HotTub_0000";
  uint32_t uptimeMs = 0;
  esp_reset_reason_t resetReason = ESP_RST_UNKNOWN;
};
