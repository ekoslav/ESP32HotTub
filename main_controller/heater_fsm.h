#pragma once

#include "types.h"

void heaterInit(const AppConfig& cfg, SystemState& state);
void heaterUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state);
void heaterSetDisabled(bool disabled, AppConfig& cfg, SystemState& state);
const char* heaterStateToString(HeaterState s);
