#pragma once

#include <TFT_eSPI.h>
#include "types.h"

void uiInit(TFT_eSPI& tft, const CydConfig& cfg);
void uiApplyRotationAndBrightness(TFT_eSPI& tft, const CydConfig& cfg);
void uiDrawCurrentScreen(TFT_eSPI& tft, const CydConfig& cfg, const TubStatus& status);
void uiUpdate(uint32_t nowMs, TFT_eSPI& tft, CydConfig& cfg, TubStatus& status);
