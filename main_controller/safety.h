#pragma once

#include "types.h"

void safetyInit(const AppConfig& cfg, SystemState& state);
void safetyUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state);
bool safetyHasCriticalFault(const SystemState& state);
void safetyTriggerFault(uint16_t faultBit, SystemState& state, AppConfig& cfg);
bool safetyClearFaults(SystemState& state, AppConfig& cfg);
String safetyFaultToString(uint16_t faultMask);
