#pragma once

#include "types.h"

void transportInit(const CydConfig& cfg);
void transportReconfigure(const CydConfig& cfg);
void transportUpdate(uint32_t nowMs, const CydConfig& cfg, TubStatus& status);

// Actions sent to main_controller
void transportSendTargetTemp(const CydConfig& cfg, float tempC);
void transportCyclePump1(const CydConfig& cfg);
void transportTogglePump2(const CydConfig& cfg);
void transportTogglePump3(const CydConfig& cfg);
void transportToggleLight(const CydConfig& cfg);
void transportSetHeaterDisabled(const CydConfig& cfg, bool disabled);
void transportSetEcoMode(const CydConfig& cfg, bool enabled);
void transportClearFault(const CydConfig& cfg);
void transportProvisionMainWifi(const char* ssid, const char* password);
void transportRequestStatus(const CydConfig& cfg);

bool transportIsWifiConnected();
String transportGetLocalIp();
String transportGetMacString();
