#pragma once

#include "types.h"

bool storageInit();
void storageLoadDefaults(AppConfig& cfg);
bool storageLoadConfig(AppConfig& cfg);
bool storageSaveConfig(const AppConfig& cfg);
bool storageFactoryReset(AppConfig& cfg);
