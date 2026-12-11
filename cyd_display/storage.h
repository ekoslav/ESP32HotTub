#pragma once

#include "types.h"

bool cydStorageInit();
void cydStorageLoad(CydConfig& cfg);
bool cydStorageSave(const CydConfig& cfg);
