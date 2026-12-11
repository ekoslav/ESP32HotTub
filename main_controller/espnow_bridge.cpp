#include "espnow_bridge.h"
#include "network.h"
#include "relays.h"
#include "safety.h"
#include "heater_fsm.h"
#include "storage.h"
#include "buzzer.h"
#include "logger.h"
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

struct QueuedEspNowCmd {
  uint8_t srcMac[6];
  int8_t rssi;
  EspNowCmdPacket pkt;
};

struct EspNowPeerRuntime {
  uint32_t lastRxMs = 0;
  int8_t lastRssi = -100;
};

static bool s_initialized = false;
static QueueHandle_t s_rxQueue = nullptr;
static uint32_t s_seqCounter = 0;
static uint32_t s_txOk = 0;
static uint32_t s_txFail = 0;
static uint32_t s_lastChannelSyncMs = 0;
static uint8_t s_lastChannel = 0;
static EspNowPeerRuntime s_peerRuntime[MAX_ESPNOW_PEERS];

static bool registerPeerInternal(const uint8_t mac[6]) {
  if (esp_now_is_peer_exist(mac)) {
    esp_now_del_peer(mac);
  }
  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, mac, 6);
  peerInfo.channel = 0;  // 0 = use current active WiFi channel
  peerInfo.encrypt = false;
  return esp_now_add_peer(&peerInfo) == ESP_OK;
}

static void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  if (!info || !data || len != sizeof(EspNowCmdPacket) || !s_rxQueue) return;

  EspNowCmdPacket pkt;
  memcpy(&pkt, data, sizeof(pkt));
  if (pkt.magic != ESPNOW_MAGIC || pkt.version != ESPNOW_PROTO_VER ||
      pkt.msgType != static_cast<uint8_t>(EspNowMsgType::COMMAND)) {
    return;
  }

  QueuedEspNowCmd item;
  memcpy(item.srcMac, info->src_addr, 6);
  item.rssi = (info->rx_ctrl) ? static_cast<int8_t>(info->rx_ctrl->rssi) : -100;
  item.pkt = pkt;
  xQueueSend(s_rxQueue, &item, 0);
}

static void onDataSent(const esp_now_send_info_t* tx_info, esp_now_send_status_t status) {
  (void)tx_info;
  if (status == ESP_NOW_SEND_SUCCESS) {
    s_txOk++;
  } else {
    s_txFail++;
  }
}

bool espNowInit(const AppConfig& cfg) {
  if (!s_rxQueue) {
    s_rxQueue = xQueueCreate(8, sizeof(QueuedEspNowCmd));
  }
  if (s_initialized) {
    esp_now_deinit();
    s_initialized = false;
  }

  if (esp_now_init() != ESP_OK) {
    logMessage(LogLevel::ERROR, "ESP-NOW init failed");
    return false;
  }
  esp_now_register_recv_cb(onDataRecv);
  esp_now_register_send_cb(onDataSent);

  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    registerPeerInternal(cfg.espnowPeers[i]);
  }
  s_lastChannel = networkGetChannel();
  s_initialized = true;
  logMessage(LogLevel::INFO, "ESP-NOW ready (%u peers, ch=%u)", cfg.espnowPeerCount, s_lastChannel);
  return true;
}

void espNowBroadcastStatus(const AppConfig& cfg, const SystemState& state) {
  if (!s_initialized || cfg.espnowPeerCount == 0) return;

  EspNowStatusPacket pkt = {};
  pkt.magic = ESPNOW_MAGIC;
  pkt.version = ESPNOW_PROTO_VER;
  pkt.msgType = static_cast<uint8_t>(EspNowMsgType::STATUS_TELEMETRY);
  pkt.seq = ++s_seqCounter;
  pkt.ct = state.sensors.avgTemp1;
  pkt.t2 = state.sensors.avgTemp2;
  pkt.tt = cfg.targetTemp;
  pkt.effectiveTt = state.effectiveTargetTemp;
  pkt.pump1 = static_cast<uint8_t>(relaysGetPump1Speed(state));
  pkt.pump2 = state.relayPump2 ? 1 : 0;
  pkt.pump3 = state.relayPump3 ? 1 : 0;
  pkt.lights = state.relayLight ? 1 : 0;
  pkt.heaterState = static_cast<uint8_t>(state.heaterState);
  pkt.flags = (cfg.heaterDisabled ? 0x01 : 0) |
              (state.overheat ? 0x02 : 0) |
              (state.freezing ? 0x04 : 0) |
              (state.ecoActiveNow ? 0x08 : 0);
  pkt.faultMask = state.activeFaults;
  pkt.wifiChannel = networkGetChannel();
  pkt.uptimeSec = state.uptimeMs / 1000UL;
  if (cfg.deviceName[0] != '\0') {
    strlcpy(pkt.deviceName, cfg.deviceName, sizeof(pkt.deviceName));
  } else {
    snprintf(pkt.deviceName, sizeof(pkt.deviceName), "Hot Tub %02X%02X", state.mac[4], state.mac[5]);
  }

  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    esp_now_send(cfg.espnowPeers[i], reinterpret_cast<const uint8_t*>(&pkt), sizeof(pkt));
  }
}

static int findPeerIndex(const uint8_t mac[6], const AppConfig& cfg) {
  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    if (memcmp(cfg.espnowPeers[i], mac, 6) == 0) return static_cast<int>(i);
  }
  return -1;
}

void espNowUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state) {
  if (!s_initialized || !s_rxQueue) return;

  // Detect WiFi channel change (e.g., after STA connect)
  if (nowMs - s_lastChannelSyncMs >= 2000) {
    s_lastChannelSyncMs = nowMs;
    uint8_t ch = networkGetChannel();
    if (ch != s_lastChannel) {
      s_lastChannel = ch;
      logMessage(LogLevel::DEBUG, "ESP-NOW WiFi channel changed to %u", ch);
    }
  }

  QueuedEspNowCmd item;
  while (xQueueReceive(s_rxQueue, &item, 0) == pdTRUE) {
    int pIdx = findPeerIndex(item.srcMac, cfg);
    if (pIdx < 0) {
      logMessage(LogLevel::WARN, "ESP-NOW ignored cmd from unregistered MAC %s",
                 espNowFormatMac(item.srcMac).c_str());
      continue;
    }

    s_peerRuntime[pIdx].lastRxMs = nowMs;
    s_peerRuntime[pIdx].lastRssi = item.rssi;
    char safeName[20];
    memcpy(safeName, item.pkt.senderName, 19);
    safeName[19] = '\0';
    if (safeName[0] != '\0' && strcmp(cfg.espnowPeerNames[pIdx], safeName) != 0) {
      strlcpy(cfg.espnowPeerNames[pIdx], safeName, 20);
      storageSaveConfig(cfg);
    }

    uint8_t result = 0;
    const EspNowCmdPacket& c = item.pkt;
    switch (static_cast<EspNowCmdCode>(c.cmdCode)) {
      case EspNowCmdCode::PING:
        espNowBroadcastStatus(cfg, state);
        break;
      case EspNowCmdCode::SET_TARGET_TEMP:
        if (c.floatArg >= TARGET_TEMP_MIN_C && c.floatArg <= TARGET_TEMP_MAX_C) {
          cfg.targetTemp = c.floatArg;
          storageSaveConfig(cfg);
          buzzerPlayClick();
        } else {
          result = 1;
        }
        break;
      case EspNowCmdCode::CYCLE_PUMP1:
        relaysCyclePump1(state);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::SET_PUMP1:
        if (!relaysSetManualPump1(static_cast<Pump1Speed>(c.boolArg), state)) {
          result = 1;
        } else {
          buzzerPlayClick();
        }
        break;
      case EspNowCmdCode::TOGGLE_PUMP2:
        relaysSetManualPump2(!state.demand.manualPump2, state);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::TOGGLE_PUMP3:
        relaysSetManualPump3(!state.demand.manualPump3, state);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::TOGGLE_LIGHT:
        relaysSetManualLight(!state.demand.manualLight, state);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::SET_HEATER_DISABLED:
        heaterSetDisabled(c.boolArg != 0, cfg, state);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::SET_ECO_MODE:
        cfg.ecoEnabled = (c.boolArg != 0);
        storageSaveConfig(cfg);
        buzzerPlayClick();
        break;
      case EspNowCmdCode::CLEAR_FAULT:
        result = safetyClearFaults(state, cfg) ? 0 : 1;
        buzzerPlayClick();
        break;
      default:
        result = 1;
        break;
    }

    EspNowAckPacket ack = {};
    ack.magic = ESPNOW_MAGIC;
    ack.version = ESPNOW_PROTO_VER;
    ack.msgType = static_cast<uint8_t>(EspNowMsgType::COMMAND_ACK);
    ack.seq = c.seq;
    ack.resultCode = result;
    ack.heaterState = static_cast<uint8_t>(state.heaterState);
    esp_now_send(item.srcMac, reinterpret_cast<const uint8_t*>(&ack), sizeof(ack));
  }
}

bool espNowAddPeer(const uint8_t mac[6], AppConfig& cfg) {
  if (findPeerIndex(mac, cfg) >= 0) return true;
  if (cfg.espnowPeerCount >= MAX_ESPNOW_PEERS) return false;
  memcpy(cfg.espnowPeers[cfg.espnowPeerCount], mac, 6);
  cfg.espnowPeerNames[cfg.espnowPeerCount][0] = '\0';
  s_peerRuntime[cfg.espnowPeerCount] = EspNowPeerRuntime{};
  cfg.espnowPeerCount++;
  if (s_initialized) {
    registerPeerInternal(mac);
  }
  storageSaveConfig(cfg);
  return true;
}

bool espNowRemovePeer(const uint8_t mac[6], AppConfig& cfg) {
  for (uint8_t i = 0; i < cfg.espnowPeerCount; i++) {
    if (memcmp(cfg.espnowPeers[i], mac, 6) == 0) {
      if (s_initialized && esp_now_is_peer_exist(mac)) {
        esp_now_del_peer(mac);
      }
      for (uint8_t j = i; j + 1 < cfg.espnowPeerCount; j++) {
        memcpy(cfg.espnowPeers[j], cfg.espnowPeers[j + 1], 6);
        strlcpy(cfg.espnowPeerNames[j], cfg.espnowPeerNames[j + 1], 20);
        s_peerRuntime[j] = s_peerRuntime[j + 1];
      }
      cfg.espnowPeerCount--;
      storageSaveConfig(cfg);
      return true;
    }
  }
  return false;
}

bool espNowParseMac(const char* str, uint8_t macOut[6]) {
  if (!str) return false;
  int v[6];
  if (sscanf(str, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
    return false;
  }
  for (int i = 0; i < 6; i++) {
    if (v[i] < 0 || v[i] > 255) return false;
    macOut[i] = static_cast<uint8_t>(v[i]);
  }
  return true;
}

String espNowFormatMac(const uint8_t mac[6]) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}

uint32_t espNowGetTxOkCount() { return s_txOk; }
uint32_t espNowGetTxFailCount() { return s_txFail; }

bool espNowIsPeerOnline(uint8_t index, uint32_t nowMs) {
  if (index >= MAX_ESPNOW_PEERS || s_peerRuntime[index].lastRxMs == 0) return false;
  return (nowMs - s_peerRuntime[index].lastRxMs) < 35000UL;
}

int8_t espNowGetPeerRssi(uint8_t index) {
  if (index >= MAX_ESPNOW_PEERS) return -100;
  return s_peerRuntime[index].lastRssi;
}

uint32_t espNowGetPeerLastSeenSec(uint8_t index, uint32_t nowMs) {
  if (index >= MAX_ESPNOW_PEERS || s_peerRuntime[index].lastRxMs == 0) return 0;
  return (nowMs - s_peerRuntime[index].lastRxMs) / 1000UL;
}

uint8_t espNowGetOnlineCount(uint32_t nowMs, const AppConfig& cfg) {
  uint8_t cnt = 0;
  for (uint8_t i = 0; i < cfg.espnowPeerCount && i < MAX_ESPNOW_PEERS; i++) {
    if (espNowIsPeerOnline(i, nowMs)) cnt++;
  }
  return cnt;
}
