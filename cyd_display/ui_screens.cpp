#include "ui_screens.h"
#include "ui_keyboard.h"
#include "touch_xpt2046.h"
#include "storage.h"
#include "transport.h"
#include <WiFi.h>
#if defined(BOARD_CYD_S3_28C)
#include <Wire.h>
#include <ESP_I2S.h>
#include <math.h>
#endif

static CydScreen s_screen = CydScreen::MAIN;
static uint32_t s_lastTouchMs = 0;
static uint32_t s_lastRedrawMs = 0;
static uint32_t s_lastActivityMs = 0;
static uint32_t s_lastLdrMs = 0;
static float s_ldrSmoothMv = 800.0f;
static bool s_backlightSleeping = false;
static bool s_mainStaticDrawn = false;
static bool s_emergStaticDrawn = false;
static bool s_alarmMuted = false;
static bool s_emergencyDismissed = false;
static String s_lastFaultKey;
static uint32_t s_lastAlarmBeepMs = 0;
static uint8_t s_alarmBeepPhase = 0;

static const uint8_t BRIGHT_STEPS[] = {12, 35, 75, 140, 255};

// WiFi Scan state
static constexpr int MAX_SCAN_RESULTS = 20;
static String s_scanSsids[MAX_SCAN_RESULTS];
static int s_scanRssi[MAX_SCAN_RESULTS];
static bool s_scanEnc[MAX_SCAN_RESULTS];
static int s_scanCount = 0;
static int s_scanPage = 0;
static bool s_scanPending = false;
static String s_selectedSsid;

enum class KbTarget : uint8_t { NONE = 0, WIFI_PASSWORD = 1, CONTROLLER_IP = 2 };
static KbTarget s_kbTarget = KbTarget::NONE;

static const char* transportLabel(TransportMode m) {
  switch (m) {
    case TransportMode::SERIAL_WIRED:    return "Serial (Wired)";
    case TransportMode::ESPNOW_WIRELESS: return "ESP-NOW (Wireless)";
    case TransportMode::WIFI_HTTP:       return "WiFi HTTP";
    default:                             return "Serial";
  }
}

void uiApplyRotationAndBrightness(TFT_eSPI& tft, const CydConfig& cfg) {
  tft.setRotation(cfg.rotated180 ? 3 : 1);
  touchSetRotation(cfg.rotated180);
  ledcWrite(PIN_TFT_BL, cfg.brightness);
  s_mainStaticDrawn = false;
  s_emergStaticDrawn = false;
}

static bool isNightTime(const CydConfig& cfg, const TubStatus& st) {
  if (st.clockStr[0] < '0' || st.clockStr[0] > '9' || st.clockStr[3] < '0' || st.clockStr[3] > '9') return false;
  int hh = (st.clockStr[0] - '0') * 10 + (st.clockStr[1] - '0');
  int mm = (st.clockStr[3] - '0') * 10 + (st.clockStr[4] - '0');
  int nowMin = hh * 60 + mm;
  int nightMin = cfg.nightStartHour * 60 + cfg.nightStartMin;
  int dayMin = cfg.dayStartHour * 60 + cfg.dayStartMin;
  if (nightMin == dayMin) return false;
  if (nightMin > dayMin) return (nowMin >= nightMin || nowMin < dayMin);
  return (nowMin >= nightMin && nowMin < dayMin);
}

static void drawSunMoonIcon(TFT_eSPI& tft, int cx, int cy, bool night, bool sleepEnabled) {
  if (night) {
    uint16_t col = sleepEnabled ? TFT_CYAN : TFT_DARKGREY;
    tft.fillCircle(cx, cy, 5, col);
    tft.fillCircle(cx + 3, cy - 2, 4, 0x0010);  // Crescent cutout
  } else {
    uint16_t col = sleepEnabled ? TFT_YELLOW : TFT_DARKGREY;
    tft.fillCircle(cx, cy, 4, col);
    // Short sun rays
    tft.drawPixel(cx, cy - 6, col);
    tft.drawPixel(cx, cy + 6, col);
    tft.drawPixel(cx - 6, cy, col);
    tft.drawPixel(cx + 6, cy, col);
    tft.drawPixel(cx - 4, cy - 4, col);
    tft.drawPixel(cx + 4, cy - 4, col);
    tft.drawPixel(cx - 4, cy + 4, col);
    tft.drawPixel(cx + 4, cy + 4, col);
  }
}

static void drawMainDynamic(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& st) {
  tft.setTextDatum(MC_DATUM);

  // Header label (deviceName when connected over WiFi/ESP-NOW, else "Water temperature")
  tft.fillRect(66, 6, 188, 20, 0x0010);
  const char* hdr = (st.valid && strlen(st.deviceName) > 0 && cfg.transport != TransportMode::SERIAL_WIRED)
                        ? st.deviceName
                        : "Water temperature";
  tft.setTextColor((st.valid && strlen(st.deviceName) > 0 && cfg.transport != TransportMode::SERIAL_WIRED) ? TFT_CYAN : TFT_LIGHTGREY, 0x0010);
  tft.drawString(hdr, 160, 16, 2);

  // Water temp
  char tempBuf[16];
  if (!st.valid) snprintf(tempBuf, sizeof(tempBuf), "--.- C");
  else if (st.waterTemp < -100.0f) snprintf(tempBuf, sizeof(tempBuf), "FAULT");
  else snprintf(tempBuf, sizeof(tempBuf), "%.1f C", st.waterTemp);

  tft.fillRect(72, 30, 176, 36, 0x0010);
  uint16_t tempCol = st.overheat ? TFT_RED : (st.freezing ? TFT_CYAN : TFT_WHITE);
  tft.setTextColor(tempCol, 0x0010);
  tft.drawString(tempBuf, 160, 48, 4);

  // Compact status pill (Heater / Eco / Fault)
  String pill = String(st.heaterState);
  if (st.ecoActive) pill += " | ECO";
  if (strcmp(st.fault, "NONE") != 0 && strlen(st.fault) > 0) pill = String("FLT: ") + st.fault;
  uint16_t pillBg = (strcmp(st.fault, "NONE") != 0 && strlen(st.fault) > 0) ? TFT_RED
                    : (st.heaterOn ? TFT_ORANGE : 0x01CF);
  tft.fillRoundRect(68, 70, 184, 20, 6, pillBg);
  tft.setTextColor(st.heaterOn ? TFT_BLACK : TFT_WHITE, pillBg);
  tft.drawString(pill, 160, 80, 2);

  // Target temperature value
  char ttBuf[12];
  snprintf(ttBuf, sizeof(ttBuf), "%.1fC", st.targetTemp);
  tft.fillRect(118, 114, 84, 36, 0x0010);
  tft.setTextColor(TFT_WHITE, 0x0010);
  tft.drawString(ttBuf, 160, 132, 4);

  // Clock + link badge + WiFi/ESP-NOW signal bars + Sun/Moon icon
  tft.fillRect(6, 152, 308, 42, 0x0010);
  tft.setTextColor(TFT_CYAN, 0x0010);
  tft.drawString(st.clockStr, 160, 168, 4);

  bool nightNow = isNightTime(cfg, st);
  drawSunMoonIcon(tft, 250, 187, nightNow, cfg.nightSleepEnabled);

  if (cfg.transport == TransportMode::WIFI_HTTP || cfg.transport == TransportMode::ESPNOW_WIRELESS) {
    bool isWifi = (cfg.transport == TransportMode::WIFI_HTTP);
    bool linkUp = isWifi ? transportIsWifiConnected()
                         : (st.valid && (millis() - st.lastRxMs < 25000));
    int rssi = !linkUp ? -100 : (isWifi ? WiFi.RSSI() : st.espnowRssi);
    int bars = !linkUp ? 0 : (rssi >= -55 ? 4 : (rssi >= -68 ? 3 : (rssi >= -78 ? 2 : (rssi >= -88 ? 1 : 0))));
    if (isWifi) {
      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(linkUp ? TFT_LIGHTGREY : TFT_DARKGREY, 0x0010);
      tft.drawString(linkUp ? transportGetLocalIp() : "No IP", 112, 187, 1);
    }
    int bx = 118;
    int by = 192;
    for (int i = 0; i < 4; i++) {
      int bh = 4 + i * 3;
      uint16_t col = (i < bars) ? (bars >= 2 ? TFT_GREEN : TFT_YELLOW) : TFT_DARKGREY;
      tft.fillRect(bx + i * 5, by - bh, 3, bh, col);
    }
    char wBuf[24];
    const char* tag = isWifi ? "WiFi" : "NOW";
    if (linkUp) snprintf(wBuf, sizeof(wBuf), "%s %ddBm", tag, rssi);
    else snprintf(wBuf, sizeof(wBuf), "%s Wait..", tag);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(linkUp ? TFT_GREEN : TFT_RED, 0x0010);
    tft.drawString(wBuf, bx + 24, 187, 1);
    tft.setTextDatum(MC_DATUM);
  } else {
    tft.setTextColor(TFT_DARKGREY, 0x0010);
    tft.drawString(transportLabel(cfg.transport), 150, 188, 1);
  }

  // Bottom 4 equipment buttons: pump1, pump2, pump3, lights
  const char* p1Lbl = (st.pump1 == 2) ? "P1 HI" : (st.pump1 == 1 ? "P1 LO" : "pump1");
  struct Btn { int x; const char* lbl; bool active; };
  Btn btns[4] = {
    {8,   p1Lbl,    st.pump1 > 0},
    {85,  "pump2",  st.pump2},
    {162, "pump3",  st.pump3},
    {239, "lights", st.lights}
  };
  for (const auto& b : btns) {
    uint16_t bg = b.active ? TFT_ORANGE : 0x03BF;
    tft.fillRoundRect(b.x, 198, 73, 36, 6, bg);
    tft.drawRoundRect(b.x, 198, 73, 36, 6, TFT_CYAN);
    tft.setTextColor(b.active ? TFT_BLACK : TFT_WHITE, bg);
    tft.drawString(b.lbl, b.x + 36, 216, 2);
  }
}

static void drawMainScreen(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& st) {
  if (!s_mainStaticDrawn) {
    tft.fillScreen(0x0010);  // Deep spa blue

    // Top-left: Rotate 180° icon button
    tft.fillRoundRect(10, 8, 52, 34, 6, 0x02BF);
    tft.drawRoundRect(10, 8, 52, 34, 6, TFT_CYAN);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, 0x02BF);
    tft.drawString("ROT", 36, 25, 2);

    // Top-right: Settings gear icon button
    tft.fillRoundRect(258, 8, 52, 34, 6, 0x02BF);
    tft.drawRoundRect(258, 8, 52, 34, 6, TFT_CYAN);
    tft.drawString("SET", 284, 25, 2);

    // Static headers & Target -/+ buttons
    tft.setTextColor(TFT_LIGHTGREY, 0x0010);
    tft.drawString("Target temperature", 160, 102, 2);

    tft.fillRoundRect(68, 114, 46, 36, 6, 0x03BF);
    tft.setTextColor(TFT_WHITE, 0x03BF);
    tft.drawString("-", 91, 132, 4);

    tft.fillRoundRect(206, 114, 46, 36, 6, 0x03BF);
    tft.drawString("+", 229, 132, 4);

    s_mainStaticDrawn = true;
  }

  drawMainDynamic(tft, cfg, st);
}

static void drawSettingsScreen(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& st) {
  tft.fillScreen(0x0841);
  tft.fillRect(0, 0, 320, 36, TFT_NAVY);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  tft.drawString("Settings & Control", 160, 18, 2);

  tft.fillRoundRect(6, 4, 54, 28, 5, 0x03BF);
  tft.drawString("BACK", 33, 18, 2);
  static const char* kVolLabels[] = {"Mute", "1", "2", "3", "4", "Max"};
  uint8_t vIdx = min<uint8_t>(cfg.speakerVolume, 5);
  char volLbl[16];
  snprintf(volLbl, sizeof(volLbl), "Vol: %s", kVolLabels[vIdx]);
  uint16_t volCol = (vIdx == 0) ? 0x2124 : TFT_DARKGREEN;
  tft.fillRoundRect(234, 4, 80, 28, 5, volCol);
  tft.drawRoundRect(234, 4, 80, 28, 5, TFT_CYAN);
  tft.drawString(volLbl, 274, 18, 2);

  auto btn = [&](int x, int y, int w, int h, const char* lbl, uint16_t bg) {
    tft.fillRoundRect(x, y, w, h, 6, bg);
    tft.drawRoundRect(x, y, w, h, 6, TFT_CYAN);
    tft.setTextColor(TFT_WHITE, bg);
    tft.drawString(lbl, x + w / 2, y + h / 2, 2);
  };

  // Row 1: Transport Mode + Night Sleep Timeout
  String modeStr = String("Mode: ") + transportLabel(cfg.transport);
  btn(8, 44, 174, 36, modeStr.c_str(), 0x02BF);
  char nsBuf[24];
  snprintf(nsBuf, sizeof(nsBuf), "Night: %s %us", cfg.nightSleepEnabled ? "ON" : "OFF", cfg.nightTimeoutSec);
  btn(188, 44, 124, 36, nsBuf, cfg.nightSleepEnabled ? TFT_BLUE : 0x2124);

  // Row 2: Main Controller toggles
  btn(8, 88, 98, 36, st.ecoEnabled ? "Eco: ON" : "Eco: OFF", st.ecoEnabled ? TFT_DARKGREEN : 0x2124);
  btn(112, 88, 106, 36, st.heaterDisabled ? "Heat: DIS" : "Heat: EN", st.heaterDisabled ? TFT_MAROON : TFT_DARKGREEN);
  btn(224, 88, 88, 36, "Clear Flt", TFT_RED);

  // Row 3: Scan WiFi & Controller IP
  btn(8, 132, 148, 36, "Scan WiFi", TFT_BLUE);
  String ipLbl = String("IP: ") + cfg.controllerIp;
  btn(164, 132, 148, 36, ipLbl.c_str(), 0x2124);

  // Row 4: Brightness - / Auto / +
  char brtLbl[16];
  if (cfg.autoBrightness) snprintf(brtLbl, sizeof(brtLbl), "Auto: ON");
  else snprintf(brtLbl, sizeof(brtLbl), "Brt: %d%%", (cfg.brightness * 100) / 255);
  btn(8, 176, 86, 36, "Bright -", 0x2124);
  btn(100, 176, 120, 36, brtLbl, cfg.autoBrightness ? TFT_DARKGREEN : 0x02BF);
  btn(226, 176, 86, 36, "Bright +", 0x2124);

  tft.setTextColor(TFT_LIGHTGREY, 0x0841);
  String info = "CYD MAC: " + transportGetMacString() + " | IP: " + transportGetLocalIp();
  tft.drawString(info, 160, 226, 1);
}

static void startWifiScan(TFT_eSPI& tft) {
  s_scanCount = 0;
  s_scanPage = 0;
  s_scanPending = true;
  tft.fillScreen(0x0841);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_CYAN, 0x0841);
  tft.drawString("Scanning 2.4GHz WiFi...", 160, 120, 2);
  WiFi.mode(WIFI_STA);
  WiFi.scanDelete();
  WiFi.scanNetworks(true);  // Non-blocking async scan
}

static void drawWifiScanScreen(TFT_eSPI& tft) {
  tft.fillScreen(0x0841);
  tft.fillRect(0, 0, 320, 36, TFT_NAVY);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  tft.drawString("Select WiFi Network", 160, 18, 2);

  tft.fillRoundRect(6, 4, 54, 28, 5, 0x03BF);
  tft.drawString("BACK", 33, 18, 2);
  tft.fillRoundRect(250, 4, 64, 28, 5, TFT_BLUE);
  tft.drawString("SCAN", 282, 18, 2);

  if (s_scanCount == 0) {
    tft.setTextColor(TFT_YELLOW, 0x0841);
    tft.drawString("No networks found", 160, 110, 2);
    return;
  }

  int startIdx = s_scanPage * 5;
  for (int i = 0; i < 5 && (startIdx + i) < s_scanCount; i++) {
    int idx = startIdx + i;
    int y = 42 + i * 32;
    tft.fillRoundRect(8, y, 304, 28, 5, 0x2124);
    tft.drawRoundRect(8, y, 304, 28, 5, TFT_DARKGREY);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(TFT_WHITE, 0x2124);
    String line = s_scanSsids[idx];
    if (line.length() > 22) line = line.substring(0, 22);
    tft.drawString(line, 16, y + 14, 2);

    tft.setTextDatum(MR_DATUM);
    char meta[20];
    snprintf(meta, sizeof(meta), "%d dBm %s", s_scanRssi[idx], s_scanEnc[idx] ? "*" : "");
    tft.setTextColor(TFT_CYAN, 0x2124);
    tft.drawString(meta, 304, y + 14, 1);
  }

  tft.setTextDatum(MC_DATUM);
  tft.fillRoundRect(8, 206, 90, 28, 5, 0x02BF);
  tft.setTextColor(TFT_WHITE, 0x02BF);
  tft.drawString("PREV", 53, 220, 2);

  tft.fillRoundRect(222, 206, 90, 28, 5, 0x02BF);
  tft.drawString("NEXT", 267, 220, 2);
}

#if defined(BOARD_CYD_32_CAPACITIVE)
static void initDisplayST7789(TFT_eSPI& tft, bool bgr, bool invert) {
  tft.startWrite();
  tft.writecommand(0x11); delay(120);
  tft.writecommand(0x13);
  tft.writecommand(0x36);
  tft.writedata((0x20 | 0x40) | (bgr ? 0x08 : 0x00));
  tft.writecommand(0x3A); tft.writedata(0x55); delay(10);
  tft.writecommand(0xB2); tft.writedata(0x0C); tft.writedata(0x0C); tft.writedata(0x00); tft.writedata(0x33); tft.writedata(0x33);
  tft.writecommand(0xB7); tft.writedata(0x35);
  tft.writecommand(0xBB); tft.writedata(0x28);
  tft.writecommand(0xC0); tft.writedata(0x0C);
  tft.writecommand(0xC2); tft.writedata(0x01); tft.writedata(0xFF);
  tft.writecommand(0xC3); tft.writedata(0x10);
  tft.writecommand(0xC4); tft.writedata(0x20);
  tft.writecommand(0xC6); tft.writedata(0x0F);
  tft.writecommand(0xD0); tft.writedata(0xA4); tft.writedata(0xA1);
  tft.writecommand(invert ? 0x21 : 0x20);
  tft.writecommand(0x29); delay(50);
  tft.endWrite();
}
#endif

static uint32_t s_toneEndMs = 0;
static bool s_toneActive = false;

#if defined(BOARD_CYD_S3_28C)
static I2SClass s_i2s;
static bool s_audioReady = false;
static volatile uint32_t s_s3ToneFreq = 1400;
static volatile uint32_t s_s3ToneEndMs = 0;
static volatile uint8_t s_s3ToneVol = 0;

static void es8311WriteReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

static void audioS3Task(void* arg) {
  (void)arg;
  static constexpr uint32_t SAMPLE_RATE = 16000;
  static constexpr size_t FRAMES = 128;
  int16_t buf[FRAMES * 2];
  float phase = 0.0f;
  static const int16_t kAmpTable[] = {0, 400, 1200, 3200, 8000, 18000};

  for (;;) {
    uint32_t nowMs = millis();
    uint8_t vol = s_s3ToneVol;
    if (s_audioReady && vol > 0 && static_cast<int32_t>(s_s3ToneEndMs - nowMs) > 0) {
      int16_t amp = kAmpTable[min<uint8_t>(vol, 5)];
      float step = 2.0f * 3.14159265f * static_cast<float>(s_s3ToneFreq) / static_cast<float>(SAMPLE_RATE);
      for (size_t i = 0; i < FRAMES; i++) {
        int16_t s = static_cast<int16_t>(sinf(phase) * amp);
        buf[i * 2] = s;
        buf[i * 2 + 1] = s;
        phase += step;
        if (phase >= 2.0f * 3.14159265f) phase -= 2.0f * 3.14159265f;
      }
      s_i2s.write(reinterpret_cast<const uint8_t*>(buf), sizeof(buf));
    } else {
      phase = 0.0f;
      memset(buf, 0, sizeof(buf));
      s_i2s.write(reinterpret_cast<const uint8_t*>(buf), sizeof(buf));
    }
  }
}

static void audioS3Init() {
  pinMode(PIN_AUDIO_EN, OUTPUT);
  digitalWrite(PIN_AUDIO_EN, LOW);  // Enable onboard audio amp (active LOW)

  s_i2s.setPins(PIN_I2S_SCK, PIN_I2S_LRC, PIN_I2S_DO, -1, PIN_I2S_MCK);
  if (!s_i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) {
    Serial.println("[AUDIO] I2S begin failed");
    return;
  }

  Wire.begin(CAP_TOUCH_SDA, CAP_TOUCH_SCL);
  Serial.print("[AUDIO] I2C devices:");
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", addr);
  }
  Serial.println();

  Wire.beginTransmission(ES8311_ADDR);
  uint8_t err = Wire.endTransmission();
  if (err != 0) {
    Serial.printf("[AUDIO] ES8311 not found at 0x%02X (err=%u)\n", ES8311_ADDR, err);
    return;
  }
  Serial.println("[AUDIO] ES8311 found, initializing...");

  es8311WriteReg(0x00, 0x1F);
  delay(20);
  es8311WriteReg(0x00, 0x00);
  es8311WriteReg(0x00, 0x80);
  es8311WriteReg(0x01, 0x3F);
  es8311WriteReg(0x02, 0x00);
  es8311WriteReg(0x03, 0x10);
  es8311WriteReg(0x04, 0x10);
  es8311WriteReg(0x05, 0x00);
  es8311WriteReg(0x06, 0x07);
  es8311WriteReg(0x07, 0x00);
  es8311WriteReg(0x08, 0xFF);
  es8311WriteReg(0x09, 0x0C);
  es8311WriteReg(0x0A, 0x0C);
  es8311WriteReg(0x0B, 0x00);
  es8311WriteReg(0x0C, 0x00);
  es8311WriteReg(0x0D, 0x01);
  es8311WriteReg(0x0E, 0x02);
  es8311WriteReg(0x0F, 0x00);
  es8311WriteReg(0x10, 0x1F);
  es8311WriteReg(0x11, 0x7F);
  es8311WriteReg(0x12, 0x00);
  es8311WriteReg(0x13, 0x10);
  es8311WriteReg(0x14, 0x1A);
  es8311WriteReg(0x16, 0x24);
  es8311WriteReg(0x17, 0xC8);
  es8311WriteReg(0x1B, 0x0A);
  es8311WriteReg(0x1C, 0x6A);
  es8311WriteReg(0x31, 0x00);
  es8311WriteReg(0x32, 0xBF);
  es8311WriteReg(0x37, 0x08);
  es8311WriteReg(0x44, 0x58);

  s_audioReady = true;
  Serial.println("[AUDIO] ES8311 ready");
  xTaskCreatePinnedToCore(audioS3Task, "cyd_s3_audio", 3072, nullptr, 1, nullptr, 0);
}
#endif

static void speakerStopTone() {
#ifdef PIN_CYD_SPEAKER
  ledcWrite(PIN_CYD_SPEAKER, 0);
#elif defined(BOARD_CYD_S3_28C)
  s_s3ToneVol = 0;
#endif
  s_toneActive = false;
}

static void speakerPlayTone(uint32_t freqHz, uint32_t durationMs, uint8_t volLevel) {
#ifdef PIN_CYD_SPEAKER
  static const uint8_t kVolDuty[] = {0, 3, 8, 20, 52, 128};
  uint8_t duty = kVolDuty[min<uint8_t>(volLevel, 5)];
  if (duty == 0) {
    speakerStopTone();
    return;
  }
  ledcChangeFrequency(PIN_CYD_SPEAKER, freqHz, 8);
  ledcWrite(PIN_CYD_SPEAKER, duty);
  s_toneEndMs = millis() + durationMs;
  s_toneActive = true;
#elif defined(BOARD_CYD_S3_28C)
  if (volLevel == 0 || !s_audioReady) {
    speakerStopTone();
    return;
  }
  s_s3ToneFreq = freqHz;
  s_s3ToneEndMs = millis() + durationMs;
  s_s3ToneVol = volLevel;
  s_toneActive = true;
#else
  (void)freqHz; (void)durationMs; (void)volLevel;
#endif
}

static void speakerUpdate(uint32_t nowMs) {
  if (s_toneActive && static_cast<int32_t>(nowMs - s_toneEndMs) >= 0) {
    speakerStopTone();
  }
}

void uiInit(TFT_eSPI& tft, const CydConfig& cfg) {
#ifdef PIN_CYD_SPEAKER
  ledcAttach(PIN_CYD_SPEAKER, 1400, 8);
#endif
  speakerStopTone();
#ifdef PIN_CYD_LDR
  analogSetPinAttenuation(PIN_CYD_LDR, ADC_11db);
#endif
  tft.init();
#if defined(BOARD_CYD_32_CAPACITIVE)
  initDisplayST7789(tft, true, true);
#elif defined(BOARD_CYD_S3_28C)
  tft.invertDisplay(true);
#endif
  ledcAttach(PIN_TFT_BL, 5000, 8);  // Must be AFTER tft.init() so TFT_eSPI doesn't overwrite BL pin matrix
  touchInit();
#if defined(BOARD_CYD_S3_28C)
  audioS3Init();
#endif
  uiApplyRotationAndBrightness(tft, cfg);
  s_screen = CydScreen::MAIN;
  s_lastActivityMs = millis();
  s_backlightSleeping = false;
}

static void playTouchBeep(uint8_t volLevel) {
  speakerPlayTone(1400, 35, volLevel);
}

static bool hasFaultLockout(const TubStatus& st) {
  return st.valid && (st.overheat || (strlen(st.fault) > 0 && strcmp(st.fault, "NONE") != 0));
}

static bool isEmergencyActive(const TubStatus& st) {
  return st.valid && (st.freezing || hasFaultLockout(st));
}

static void getEmergencyDetails(const TubStatus& st, const char*& titleOut, const char*& line1Out, const char*& line2Out) {
  static const struct {
    const char* token;
    const char* title;
    const char* line1;
    const char* line2;
  } kInfo[] = {
    {"WATER_OVERHEAT",  "WATER OVERHEAT",  "Water exceeded safe temp limit.",   "Heater locked out; Pump 1 cooling."},
    {"OUTLET_HILIMIT",  "OUTLET HI-LIMIT", "Heater outlet temp too high.",      "Check water flow & circulation."},
    {"LOW_FLOW_DELTA",  "LOW WATER FLOW",  "Excessive temp rise in heater.",    "Check filter, jets & airlocks."},
    {"SENSOR1_FAULT",   "SENSOR 1 FAULT",  "Water temp probe error/unplugged.", "Inspect sensor 1 probe & wiring."},
    {"SENSOR2_FAULT",   "SENSOR 2 FAULT",  "Outlet temp probe error/unplugged.","Inspect sensor 2 probe & wiring."},
    {"RELAY_INTERLOCK", "RELAY INTERLOCK", "Heater interlock fault detected.",  "Heater locked out for safety."},
  };
  for (const auto& item : kInfo) {
    if (strstr(st.fault, item.token) != nullptr) {
      titleOut = item.title;
      line1Out = item.line1;
      line2Out = item.line2;
      return;
    }
  }
  titleOut = st.overheat ? "OVERHEAT LOCKOUT" : "EMERGENCY LOCKOUT";
  line1Out = "Safety fault active on controller.";
  line2Out = "Inspect hot tub before clearing.";
}

static void drawEmergencyScreen(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& st) {
  const bool freezeOnly = st.freezing && !hasFaultLockout(st);
  const uint16_t bg = freezeOnly ? 0x0010 : 0x2000;
  const uint16_t hdrBg = freezeOnly ? 0x02BF : TFT_RED;
  const uint16_t pillBg = freezeOnly ? 0x01CF : 0x4000;
  const uint16_t pillBd = freezeOnly ? TFT_CYAN : TFT_RED;

  if (!s_emergStaticDrawn) {
    tft.fillScreen(bg);
    tft.fillRect(0, 0, 320, 38, hdrBg);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, hdrBg);
    tft.drawString(freezeOnly ? "! FREEZE WARNING !" : "! EMERGENCY !", 160, 19, 4);

    const char* title = nullptr;
    const char* line1 = nullptr;
    const char* line2 = nullptr;
    if (freezeOnly) {
      title = "FREEZE PROTECTION";
      line1 = "Water <= 4.0C. Freeze risk!";
      line2 = "Pump 1 & heater active until 8C.";
    } else {
      getEmergencyDetails(st, title, line1, line2);
    }

    tft.setTextColor(freezeOnly ? TFT_CYAN : TFT_YELLOW, bg);
    tft.drawString(title, 160, 58, 4);

    tft.setTextColor(TFT_WHITE, bg);
    tft.drawString(line1, 160, 88, 2);
    tft.drawString(line2, 160, 108, 2);

    // Status / fault code pill
    tft.fillRoundRect(16, 126, 288, 22, 5, pillBg);
    tft.drawRoundRect(16, 126, 288, 22, 5, pillBd);
    tft.setTextColor(freezeOnly ? TFT_WHITE : TFT_YELLOW, pillBg);
    String fltLine = freezeOnly ? String("AUTO-CLEARS ABOVE 8.0 C") : (String("FAULT: ") + st.fault);
    if (fltLine.length() > 36) fltLine = fltLine.substring(0, 36);
    tft.drawString(fltLine, 160, 137, 2);

    auto drawBtn = [&](int x, int y, int w, int h, const char* lbl, uint16_t btnBg) {
      tft.fillRoundRect(x, y, w, h, 6, btnBg);
      tft.drawRoundRect(x, y, w, h, 6, TFT_WHITE);
      tft.setTextColor(TFT_WHITE, btnBg);
      tft.drawString(lbl, x + w / 2, y + h / 2, 2);
    };

    const char* muteLbl = !cfg.alarmAudioEnabled ? "AUDIO OFF" : (s_alarmMuted ? "MUTED" : "MUTE ALARM");
    uint16_t muteBg = (!cfg.alarmAudioEnabled || s_alarmMuted) ? 0x2124 : 0xCA00;
    drawBtn(8, 186, 116, 44, muteLbl, muteBg);
    if (freezeOnly) {
      drawBtn(130, 186, 182, 44, "HIDE", 0x2124);
    } else {
      drawBtn(130, 186, 116, 44, "CLEAR FLT", TFT_RED);
      drawBtn(252, 186, 60, 44, "HIDE", 0x2124);
    }
    s_emergStaticDrawn = true;
  }

  // Dynamic live temperatures + heater state
  char temps[48];
  snprintf(temps, sizeof(temps), "Water: %.1fC  Outlet: %.1fC  [%s]",
           st.waterTemp, st.outletTemp, st.heaterState);
  tft.fillRect(6, 152, 308, 24, bg);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_LIGHTGREY, bg);
  tft.drawString(temps, 160, 164, 2);
}

void uiDrawCurrentScreen(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& status) {
  if (s_screen == CydScreen::MAIN) {
    s_mainStaticDrawn = false;
    drawMainScreen(tft, cfg, status);
  }
  else if (s_screen == CydScreen::SETTINGS) drawSettingsScreen(tft, cfg, status);
  else if (s_screen == CydScreen::WIFI_SCAN) drawWifiScanScreen(tft);
  else if (s_screen == CydScreen::EMERGENCY) {
    s_emergStaticDrawn = false;
    drawEmergencyScreen(tft, cfg, status);
  }
}

void uiUpdate(uint32_t nowMs, TFT_eSPI& tft, CydConfig& cfg, TubStatus& status) {
  speakerUpdate(nowMs);

  // Handle async WiFi scan completion
  if (s_scanPending) {
    int n = WiFi.scanComplete();
    if (n >= 0) {
      s_scanPending = false;
      s_scanCount = min(n, MAX_SCAN_RESULTS);
      for (int i = 0; i < s_scanCount; i++) {
        s_scanSsids[i] = WiFi.SSID(i);
        s_scanRssi[i] = WiFi.RSSI(i);
        s_scanEnc[i] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
      }
      WiFi.scanDelete();
      if (s_screen == CydScreen::WIFI_SCAN) drawWifiScanScreen(tft);
    }
  }

  // Emergency monitoring & non-blocking audible alarm
  bool emerg = isEmergencyActive(status);
  if (!emerg) {
    if (s_lastFaultKey.length() > 0) {
      s_lastFaultKey = "";
      s_alarmMuted = false;
      s_emergencyDismissed = false;
      s_alarmBeepPhase = 0;
      speakerStopTone();
      if (s_screen == CydScreen::EMERGENCY) {
        s_screen = CydScreen::MAIN;
        s_mainStaticDrawn = false;
        drawMainScreen(tft, cfg, status);
      }
    }
  } else {
    String faultKey = String(status.fault) + (status.overheat ? "|OH" : "") + (status.freezing ? "|FRZ" : "");
    if (faultKey != s_lastFaultKey) {
      s_lastFaultKey = faultKey;
      s_alarmMuted = false;
      s_emergencyDismissed = false;
      s_lastAlarmBeepMs = 0;
      s_alarmBeepPhase = 0;
      s_backlightSleeping = false;
      ledcWrite(PIN_TFT_BL, cfg.brightness);
      s_lastActivityMs = nowMs;
      if (s_screen != CydScreen::KEYBOARD) {
        s_screen = CydScreen::EMERGENCY;
        s_emergStaticDrawn = false;
        drawEmergencyScreen(tft, cfg, status);
      }
    } else if (!s_emergencyDismissed && s_screen != CydScreen::EMERGENCY && s_screen != CydScreen::KEYBOARD) {
      s_screen = CydScreen::EMERGENCY;
      s_emergStaticDrawn = false;
      drawEmergencyScreen(tft, cfg, status);
    }

    if (cfg.alarmAudioEnabled && cfg.speakerVolume > 0 && !s_alarmMuted) {
      if (s_alarmBeepPhase == 0 && (s_lastAlarmBeepMs == 0 || nowMs - s_lastAlarmBeepMs >= 4000)) {
        speakerPlayTone(2200, 120, cfg.speakerVolume);
        s_lastAlarmBeepMs = nowMs;
        s_alarmBeepPhase = 1;
      } else if (s_alarmBeepPhase == 1 && (nowMs - s_lastAlarmBeepMs >= 200)) {
        speakerPlayTone(1800, 150, cfg.speakerVolume);
        s_alarmBeepPhase = 0;
      }
    }
  }

  // Periodic refresh on Main or Emergency Screen
  if ((s_screen == CydScreen::MAIN || s_screen == CydScreen::EMERGENCY) &&
      !s_backlightSleeping && (nowMs - s_lastRedrawMs >= 1000)) {
    s_lastRedrawMs = nowMs;
    if (s_screen == CydScreen::EMERGENCY) drawEmergencyScreen(tft, cfg, status);
    else drawMainScreen(tft, cfg, status);
  }

  // Night backlight auto-off
  if (cfg.nightSleepEnabled && isNightTime(cfg, status) && !s_backlightSleeping) {
    if (nowMs - s_lastActivityMs >= static_cast<uint32_t>(cfg.nightTimeoutSec) * 1000UL) {
      s_backlightSleeping = true;
      ledcWrite(PIN_TFT_BL, 0);
    }
  }

#ifdef PIN_CYD_LDR
  // LDR auto-brightness when awake
  if (cfg.autoBrightness && !s_backlightSleeping && (nowMs - s_lastLdrMs >= 500)) {
    s_lastLdrMs = nowMs;
    uint32_t mv = analogReadMilliVolts(PIN_CYD_LDR);
    s_ldrSmoothMv = (s_ldrSmoothMv * 0.7f) + (static_cast<float>(mv) * 0.3f);
    // CYD LDR: ~200mV in bright light -> 255 PWM; ~2600mV in dark -> 22 PWM
    int targetPwm = map(constrain(static_cast<int>(s_ldrSmoothMv), 200, 2600), 200, 2600, 255, 22);
    ledcWrite(PIN_TFT_BL, static_cast<uint8_t>(targetPwm));
  }
#endif

  uint16_t tx = 0, ty = 0;
  if (!touchRead(cfg.rotated180, tx, ty)) return;
  if (nowMs - s_lastTouchMs < CYD_TOUCH_DEBOUNCE_MS) return;
  s_lastTouchMs = nowMs;
  s_lastActivityMs = nowMs;
  playTouchBeep(cfg.speakerVolume);

  // If backlight was asleep, wake screen and consume this tap safely
  if (s_backlightSleeping) {
    s_backlightSleeping = false;
    ledcWrite(PIN_TFT_BL, cfg.brightness);
    return;
  }

  if (s_screen == CydScreen::KEYBOARD) {
    KeyboardResult res = keyboardHandleTouch(tft, tx, ty);
    if (res == KeyboardResult::CANCELLED) {
      s_screen = (s_kbTarget == KbTarget::WIFI_PASSWORD) ? CydScreen::WIFI_SCAN : CydScreen::SETTINGS;
      uiDrawCurrentScreen(tft, cfg, status);
    } else if (res == KeyboardResult::DONE) {
      String val = keyboardGetValue();
      if (s_kbTarget == KbTarget::WIFI_PASSWORD) {
        strlcpy(cfg.ssid, s_selectedSsid.c_str(), sizeof(cfg.ssid));
        strlcpy(cfg.password, val.c_str(), sizeof(cfg.password));
        cydStorageSave(cfg);
        if (cfg.transport == TransportMode::SERIAL_WIRED) {
          transportProvisionMainWifi(cfg.ssid, cfg.password);
        }
        s_screen = CydScreen::SETTINGS;
      } else if (s_kbTarget == KbTarget::CONTROLLER_IP) {
        strlcpy(cfg.controllerIp, val.c_str(), sizeof(cfg.controllerIp));
        cydStorageSave(cfg);
        s_screen = CydScreen::SETTINGS;
      }
      uiDrawCurrentScreen(tft, cfg, status);
    }
    return;
  }

  if (s_screen == CydScreen::MAIN) {
    // Top-left Rotate 180°
    if (tx <= 70 && ty <= 48) {
      cfg.rotated180 = !cfg.rotated180;
      cydStorageSave(cfg);
      uiApplyRotationAndBrightness(tft, cfg);
      drawMainScreen(tft, cfg, status);
      return;
    }
    // Top-right Settings Gear
    if (tx >= 250 && ty <= 48) {
      s_screen = CydScreen::SETTINGS;
      drawSettingsScreen(tft, cfg, status);
      return;
    }
    // Fault banner tap -> Open Emergency Screen
    if (ty >= 68 && ty <= 92 && isEmergencyActive(status)) {
      s_emergencyDismissed = false;
      s_screen = CydScreen::EMERGENCY;
      s_emergStaticDrawn = false;
      drawEmergencyScreen(tft, cfg, status);
      return;
    }
    // Target Temp - / +
    if (ty >= 110 && ty <= 155) {
      if (tx >= 60 && tx <= 120) {
        float nt = max(10.0f, status.targetTemp - 0.5f);
        status.targetTemp = nt;
        transportSendTargetTemp(cfg, nt);
        drawMainScreen(tft, cfg, status);
      } else if (tx >= 200 && tx <= 260) {
        float nt = min(41.0f, status.targetTemp + 0.5f);
        status.targetTemp = nt;
        transportSendTargetTemp(cfg, nt);
        drawMainScreen(tft, cfg, status);
      }
      return;
    }
    // Bottom 4 buttons
    if (ty >= 192) {
      if (tx < 82) transportCyclePump1(cfg);
      else if (tx < 160) transportTogglePump2(cfg);
      else if (tx < 236) transportTogglePump3(cfg);
      else transportToggleLight(cfg);
      drawMainScreen(tft, cfg, status);
    }
    return;
  }

  if (s_screen == CydScreen::EMERGENCY) {
    if (ty >= 182) {
      bool freezeOnly = status.freezing && !hasFaultLockout(status);
      if (tx < 126) {
        if (cfg.alarmAudioEnabled) {
          s_alarmMuted = !s_alarmMuted;
          if (s_alarmMuted) {
            speakerStopTone();
            s_alarmBeepPhase = 0;
          }
          s_emergStaticDrawn = false;
          drawEmergencyScreen(tft, cfg, status);
        }
      } else if (!freezeOnly && tx < 248) {
        transportClearFault(cfg);
        drawEmergencyScreen(tft, cfg, status);
      } else {
        s_emergencyDismissed = true;
        s_screen = CydScreen::MAIN;
        s_mainStaticDrawn = false;
        drawMainScreen(tft, cfg, status);
      }
    }
    return;
  }

  if (s_screen == CydScreen::SETTINGS) {
    if (tx <= 64 && ty <= 38) {
      s_screen = CydScreen::MAIN;
      s_mainStaticDrawn = false;
      drawMainScreen(tft, cfg, status);
      return;
    }
    if (tx >= 230 && ty <= 38) {
      cfg.speakerVolume = (cfg.speakerVolume + 1) % 6;
      if (cfg.speakerVolume == 0) {
        speakerStopTone();
        s_alarmBeepPhase = 0;
      } else {
        playTouchBeep(cfg.speakerVolume);
      }
      cydStorageSave(cfg);
      drawSettingsScreen(tft, cfg, status);
      return;
    }
    if (ty >= 42 && ty <= 82) {
      if (tx < 184) {
        int nextMode = (static_cast<int>(cfg.transport) + 1) % 3;
        cfg.transport = static_cast<TransportMode>(nextMode);
        cydStorageSave(cfg);
        transportReconfigure(cfg);
        drawSettingsScreen(tft, cfg, status);
      } else {
        // Cycle Night Sleep: ON 15s -> ON 30s -> ON 60s -> ON 120s -> ON 300s -> OFF
        if (!cfg.nightSleepEnabled) {
          cfg.nightSleepEnabled = true;
          cfg.nightTimeoutSec = 15;
        } else if (cfg.nightTimeoutSec < 30) cfg.nightTimeoutSec = 30;
        else if (cfg.nightTimeoutSec < 60) cfg.nightTimeoutSec = 60;
        else if (cfg.nightTimeoutSec < 120) cfg.nightTimeoutSec = 120;
        else if (cfg.nightTimeoutSec < 300) cfg.nightTimeoutSec = 300;
        else cfg.nightSleepEnabled = false;
        cydStorageSave(cfg);
        drawSettingsScreen(tft, cfg, status);
      }
      return;
    }
    if (ty >= 86 && ty <= 126) {
      if (tx < 108) transportSetEcoMode(cfg, !status.ecoEnabled);
      else if (tx < 220) transportSetHeaterDisabled(cfg, !status.heaterDisabled);
      else transportClearFault(cfg);
      drawSettingsScreen(tft, cfg, status);
      return;
    }
    if (ty >= 130 && ty <= 170) {
      if (tx < 160) {
        s_screen = CydScreen::WIFI_SCAN;
        startWifiScan(tft);
      } else {
        s_kbTarget = KbTarget::CONTROLLER_IP;
        s_screen = CydScreen::KEYBOARD;
        keyboardOpen(tft, "Controller IP", cfg.controllerIp, false, 39);
      }
      return;
    }
    if (ty >= 174 && ty <= 214) {
      if (tx < 96) {
        cfg.autoBrightness = false;
        uint8_t nextBrt = BRIGHT_STEPS[0];
        for (int i = 4; i >= 0; i--) {
          if (BRIGHT_STEPS[i] < cfg.brightness) { nextBrt = BRIGHT_STEPS[i]; break; }
        }
        cfg.brightness = nextBrt;
        cydStorageSave(cfg);
        ledcWrite(PIN_TFT_BL, cfg.brightness);
        drawSettingsScreen(tft, cfg, status);
      } else if (tx < 222) {
        cfg.autoBrightness = !cfg.autoBrightness;
        cydStorageSave(cfg);
        if (!cfg.autoBrightness) ledcWrite(PIN_TFT_BL, cfg.brightness);
        drawSettingsScreen(tft, cfg, status);
      } else {
        cfg.autoBrightness = false;
        uint8_t nextBrt = BRIGHT_STEPS[4];
        for (int i = 0; i < 5; i++) {
          if (BRIGHT_STEPS[i] > cfg.brightness) { nextBrt = BRIGHT_STEPS[i]; break; }
        }
        cfg.brightness = nextBrt;
        cydStorageSave(cfg);
        ledcWrite(PIN_TFT_BL, cfg.brightness);
        drawSettingsScreen(tft, cfg, status);
      }
    }
    return;
  }

  if (s_screen == CydScreen::WIFI_SCAN) {
    if (tx <= 64 && ty <= 38) {
      s_screen = CydScreen::SETTINGS;
      drawSettingsScreen(tft, cfg, status);
      return;
    }
    if (tx >= 246 && ty <= 38) {
      startWifiScan(tft);
      return;
    }
    if (ty >= 40 && ty <= 200) {
      int row = (static_cast<int>(ty) - 42) / 32;
      int idx = s_scanPage * 5 + row;
      if (row >= 0 && row < 5 && idx < s_scanCount) {
        s_selectedSsid = s_scanSsids[idx];
        s_kbTarget = KbTarget::WIFI_PASSWORD;
        s_screen = CydScreen::KEYBOARD;
        String title = "WiFi Pwd: " + s_selectedSsid;
        keyboardOpen(tft, title.c_str(), "", true, 64);
      }
      return;
    }
    if (ty >= 204) {
      if (tx < 120 && s_scanPage > 0) {
        s_scanPage--;
        drawWifiScanScreen(tft);
      } else if (tx > 200 && (s_scanPage + 1) * 5 < s_scanCount) {
        s_scanPage++;
        drawWifiScanScreen(tft);
      }
    }
  }
}
