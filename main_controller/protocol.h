#pragma once

#include "types.h"

typedef String (*OtaCommandHook)(const char* cmd, const AppConfig& cfg, SystemState& state);

void protocolInit();
void protocolSetOtaHook(OtaCommandHook hook);
void protocolUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state);
String protocolExecuteCommand(const String& line, AppConfig& cfg, SystemState& state);
String protocolBuildStatusJson(const AppConfig& cfg, const SystemState& state);
String protocolBuildUiStatusJson(const AppConfig& cfg, const SystemState& state);
void protocolBroadcastStatusNow(const AppConfig& cfg, const SystemState& state);
