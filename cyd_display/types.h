#pragma once

#include <Arduino.h>
#include "config.h"

enum class TransportMode : uint8_t {
  SERIAL_WIRED = 0,
  ESPNOW_WIRELESS = 1,
  WIFI_HTTP = 2
};

enum class CydScreen : uint8_t {
  MAIN = 0,
  SETTINGS = 1,
  WIFI_SCAN = 2,
  KEYBOARD = 3,
  EMERGENCY = 4
};

enum class EspNowMsgType : uint8_t {
  STATUS_TELEMETRY = 1,
  COMMAND = 2,
  COMMAND_ACK = 3,
  PAIR_BEACON = 4
};

enum class EspNowCmdCode : uint8_t {
  PING = 0,
  SET_TARGET_TEMP = 1,
  CYCLE_PUMP1 = 2,
  SET_PUMP1 = 3,
  TOGGLE_PUMP2 = 4,
  TOGGLE_PUMP3 = 5,
  TOGGLE_LIGHT = 6,
  SET_HEATER_DISABLED = 7,
  SET_ECO_MODE = 8,
  CLEAR_FAULT = 9
};

#pragma pack(push, 1)
struct EspNowStatusPacket {
  uint16_t magic;
  uint8_t version;
  uint8_t msgType;
  uint32_t seq;
  float ct;
  float t2;
  float tt;
  float effectiveTt;
  uint8_t pump1;
  uint8_t pump2;
  uint8_t pump3;
  uint8_t lights;
  uint8_t heaterState;
  uint8_t flags;
  uint16_t faultMask;
  uint8_t wifiChannel;
  uint32_t uptimeSec;
  char deviceName[24];
};

struct EspNowCmdPacket {
  uint16_t magic;
  uint8_t version;
  uint8_t msgType;
  uint32_t seq;
  uint8_t cmdCode;
  float floatArg;
  uint8_t boolArg;
  char senderName[20];
};

struct EspNowAckPacket {
  uint16_t magic;
  uint8_t version;
  uint8_t msgType;
  uint32_t seq;
  uint8_t resultCode;
  uint8_t heaterState;
};
#pragma pack(pop)

struct CydConfig {
  char displayName[20] = "";
  TransportMode transport = TransportMode::SERIAL_WIRED;
  bool rotated180 = false;
  uint8_t brightness = CYD_DEFAULT_BRIGHTNESS;
  bool autoBrightness = false;
  bool nightSleepEnabled = true;
  bool alarmAudioEnabled = true;
  uint8_t speakerVolume = 3;  // 0=Mute, 1..4, 5=Max
  uint16_t nightTimeoutSec = 30;
  uint8_t nightStartHour = 20;
  uint8_t nightStartMin = 0;
  uint8_t dayStartHour = 7;
  uint8_t dayStartMin = 0;

  char ssid[33] = "";
  char password[65] = "";
  char controllerIp[40] = "192.168.6.131";
  uint8_t controllerMac[6] = {0x3C, 0x8A, 0x1F, 0xA4, 0x09, 0x30};
  uint8_t espnowChannel = 1;
};

struct TubStatus {
  bool valid = false;
  uint32_t lastRxMs = 0;
  int8_t espnowRssi = -100;
  float waterTemp = 0.0f;
  float outletTemp = 0.0f;
  float targetTemp = 38.0f;
  float effectiveTarget = 38.0f;
  uint8_t pump1 = 0;  // 0=off, 1=low, 2=high
  bool pump2 = false;
  bool pump3 = false;
  bool lights = false;
  bool heaterOn = false;
  bool heaterDisabled = false;
  bool overheat = false;
  bool freezing = false;
  bool ecoEnabled = false;
  bool ecoActive = false;
  char heaterState[16] = "UNKNOWN";
  char fault[64] = "NONE";
  char clockStr[6] = "--:--";
  char touPeriod[12] = "";
  char deviceName[40] = "";
};
