#include "logger.h"
#include <stdarg.h>
#include <WiFi.h>
#include <WiFiUdp.h>

static char* s_ringBuf = nullptr;
static size_t s_capacity = 0;
static size_t s_head = 0;
static size_t s_count = 0;
static LogLineCallback s_wsCallback = nullptr;
static const AppConfig* s_syslogCfg = nullptr;
static const SystemState* s_syslogState = nullptr;
static WiFiUDP s_syslogUdp;

static const char* levelPrefix(LogLevel level) {
  switch (level) {
    case LogLevel::DEBUG:     return "[DEBUG]: ";
    case LogLevel::INFO:      return "[INFO]: ";
    case LogLevel::WARN:      return "[WARN]: ";
    case LogLevel::ERROR:     return "[ERROR]: ";
    case LogLevel::EMERGENCY: return "[EMERGENCY]: ";
    case LogLevel::UPDATE:    return "[UPDATE]: ";
    default:                  return "[INFO]: ";
  }
}

static void ringPushChar(char c) {
  if (!s_ringBuf || s_capacity == 0) return;
  s_ringBuf[s_head] = c;
  s_head = (s_head + 1) % s_capacity;
  if (s_count < s_capacity) {
    s_count++;
  }
}

static void ringPushStr(const char* str) {
  if (!str) return;
  while (*str) {
    ringPushChar(*str++);
  }
  ringPushChar('\n');
}

void loggerInit(size_t capacityBytes) {
  if (s_ringBuf) {
    free(s_ringBuf);
    s_ringBuf = nullptr;
  }
  s_capacity = capacityBytes > 256 ? capacityBytes : 256;
  s_ringBuf = static_cast<char*>(malloc(s_capacity));
  s_head = 0;
  s_count = 0;
}

void loggerSetWsCallback(LogLineCallback cb) {
  s_wsCallback = cb;
}

void loggerConfigureSyslog(const AppConfig& cfg, const SystemState& state) {
  s_syslogCfg = &cfg;
  s_syslogState = &state;
}

static int syslogSeverity(LogLevel level) {
  switch (level) {
    case LogLevel::EMERGENCY: return 2;  // Critical
    case LogLevel::ERROR:     return 3;  // Error
    case LogLevel::WARN:      return 4;  // Warning
    case LogLevel::DEBUG:     return 7;  // Debug
    default:                  return 6;  // Informational
  }
}

static void sendSyslog(LogLevel level, const char* lineBuf) {
  if (!s_syslogCfg || !s_syslogState) return;
  if (s_syslogCfg->syslogServer[0] == '\0') return;
  if (WiFi.status() != WL_CONNECTED) return;

  int pri = (16 * 8) + syslogSeverity(level);  // facility 16 (local0)
  const char* prefix = (s_syslogCfg->syslogPrefix[0] != '\0') ? s_syslogCfg->syslogPrefix : "HotTub";
  if (s_syslogUdp.beginPacket(s_syslogCfg->syslogServer, s_syslogCfg->syslogPort)) {
    s_syslogUdp.printf("<%d>%s %s: %s", pri, s_syslogState->hostname, prefix, lineBuf);
    s_syslogUdp.endPacket();
  }
}

void logMessage(LogLevel level, const char* fmt, ...) {
  char msgBuf[320];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
  va_end(args);

  char lineBuf[360];
  snprintf(lineBuf, sizeof(lineBuf), "%s%s", levelPrefix(level), msgBuf);

  Serial.println(lineBuf);
  ringPushStr(lineBuf);
  if (s_wsCallback) {
    s_wsCallback(lineBuf);
  }
  sendSyslog(level, lineBuf);
}

void logRawLine(const char* line, bool sendToSerial2) {
  if (!line) return;
  Serial.println(line);
  if (sendToSerial2) {
    Serial2.println(line);
  }
}

String loggerGetBuffer() {
  if (!s_ringBuf || s_count == 0) return String();
  String out;
  out.reserve(s_count + 1);
  size_t start = (s_head + s_capacity - s_count) % s_capacity;
  for (size_t i = 0; i < s_count; i++) {
    out += s_ringBuf[(start + i) % s_capacity];
  }
  return out;
}

void loggerClear() {
  s_head = 0;
  s_count = 0;
}
