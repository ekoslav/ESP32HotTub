#pragma once

#include "types.h"

void sensorsInit();
void sensorsUpdate(uint32_t nowMs, const AppConfig& cfg, SensorData& out);
uint32_t sensorsReadMillivolts(uint8_t pin);
bool sensorsMvToCelsius(uint32_t mv, uint32_t pullupOhms, uint32_t r25Ohms, float offset, float& tempOut);
bool sensorsCalibrate(uint8_t sensorIndex, float measuredTempC, AppConfig& cfg, SensorData& data);
void sensorsSetSimulation(bool enable, float t1, float t2, SensorData& data);
void sensorsSetFaultSimulation(bool fault1, bool fault2, SensorData& data);
