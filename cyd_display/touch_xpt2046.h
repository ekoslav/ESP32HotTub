#pragma once

#include <Arduino.h>

void touchInit();
bool touchRead(bool rotated180, uint16_t& xOut, uint16_t& yOut);
