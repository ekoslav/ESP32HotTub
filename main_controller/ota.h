#pragma once

#include "types.h"

void otaInit(SystemState& state);
void otaUpdate();
int otaCompareVersions(const String& remoteVer, const String& localVer);
String otaCheckRemoteVersion(const AppConfig& cfg);
bool otaStartRemoteUpgrade(const AppConfig& cfg, SystemState& state);
String otaHandleCliCommand(const char* cmd, const AppConfig& cfg, SystemState& state);
