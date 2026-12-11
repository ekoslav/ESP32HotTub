#pragma once

#include "types.h"
#include <time.h>

void schedulerInit();
void schedulerUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state);
TouPeriod schedulerGetOntarioTouPeriod(const struct tm& localTime);
bool schedulerIsOntarioHoliday(int year, int month, int day, int wday);
bool schedulerIsOffPeak(const struct tm& localTime, const AppConfig& cfg);
const char* schedulerTouToString(TouPeriod p);
