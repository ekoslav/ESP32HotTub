#pragma once

#include "types.h"

void relaysInit();
void relaysUpdate(uint32_t nowMs, SystemState& state, const AppConfig& cfg);
void relaysEmergencyHeaterOff(SystemState& state);
void relaysAllOff(SystemState& state);
void relaysCyclePump1(SystemState& state);
bool relaysSetManualPump1(Pump1Speed speed, SystemState& state);
void relaysSetManualPump2(bool on, SystemState& state);
void relaysSetManualPump3(bool on, SystemState& state);
void relaysSetManualLight(bool on, SystemState& state);
Pump1Speed relaysGetPump1Speed(const SystemState& state);
uint32_t relaysGetPump1RunMs(uint32_t nowMs);
