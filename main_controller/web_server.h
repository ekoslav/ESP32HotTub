#pragma once

#include "types.h"

void webServerInit(AppConfig& cfg, SystemState& state);
void webServerUpdate(uint32_t nowMs, const AppConfig& cfg, const SystemState& state);
void webServerNotifyLog(const char* line);
