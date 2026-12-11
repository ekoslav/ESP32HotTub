#pragma once

#include "types.h"

void networkInit(const AppConfig& cfg, SystemState& state);
void networkUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state);
void networkReconnect(const AppConfig& cfg, SystemState& state);
bool networkApplyTimezone(const char* ianaTz);
String networkGetIsoDateTime();
const char* networkGetMacString(const SystemState& state);
const char* networkGetHostname(const SystemState& state);
String networkGetIpString(const SystemState& state);
uint8_t networkGetChannel();
