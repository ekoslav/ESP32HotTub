#pragma once

#include <esp_now.h>
#include "types.h"

constexpr uint16_t ESPNOW_MAGIC = 0x4854;  // "HT"
constexpr uint8_t ESPNOW_PROTO_VER = 1;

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
  uint8_t pump1;          // 0=off, 1=low, 2=high
  uint8_t pump2;          // 0/1
  uint8_t pump3;          // 0/1
  uint8_t lights;         // 0/1
  uint8_t heaterState;    // HeaterState enum
  uint8_t flags;          // bit0=heaterDisabled, bit1=overheat, bit2=freezing, bit3=ecoActive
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
  uint8_t resultCode;     // 0=OK, 1=Rejected/Error
  uint8_t heaterState;
};
#pragma pack(pop)

bool espNowInit(const AppConfig& cfg);
void espNowUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state);
void espNowBroadcastStatus(const AppConfig& cfg, const SystemState& state);
bool espNowAddPeer(const uint8_t mac[6], AppConfig& cfg);
bool espNowRemovePeer(const uint8_t mac[6], AppConfig& cfg);
bool espNowParseMac(const char* str, uint8_t macOut[6]);
String espNowFormatMac(const uint8_t mac[6]);
uint32_t espNowGetTxOkCount();
uint32_t espNowGetTxFailCount();
bool espNowIsPeerOnline(uint8_t index, uint32_t nowMs);
int8_t espNowGetPeerRssi(uint8_t index);
uint32_t espNowGetPeerLastSeenSec(uint8_t index, uint32_t nowMs);
uint8_t espNowGetOnlineCount(uint32_t nowMs, const AppConfig& cfg);
