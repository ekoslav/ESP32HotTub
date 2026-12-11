#pragma once

#include <Arduino.h>

void buzzerInit();
void buzzerUpdate(uint32_t nowMs);
void buzzerPlayStartup();
void buzzerPlayClick();
void buzzerPlayWifiOk();
void buzzerPlayApMode();
void buzzerPlayAlarmPulse();
void buzzerSetMuted(bool muted);
bool buzzerIsMuted();
