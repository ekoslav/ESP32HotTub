#pragma once

#include "types.h"

void powerMeterInit();
void powerMeterUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state);
