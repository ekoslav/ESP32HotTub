#pragma once

#include "types.h"

void historyWeatherInit(const AppConfig& cfg);
void historyWeatherUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state);
void historyWeatherTriggerRefresh(const AppConfig& cfg, bool geocodeFirst);
String historyBuildJson(const AppConfig& cfg, const SystemState& state);
