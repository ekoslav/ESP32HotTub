#pragma once

#include <Arduino.h>
#include "types.h"

typedef void (*LogLineCallback)(const char* line);

void loggerInit(size_t capacityBytes);
void loggerSetWsCallback(LogLineCallback cb);
void loggerConfigureSyslog(const AppConfig& cfg, const SystemState& state);
void logMessage(LogLevel level, const char* fmt, ...);
void logRawLine(const char* line, bool sendToSerial2);
String loggerGetBuffer();
void loggerClear();
