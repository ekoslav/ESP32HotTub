#pragma once

#include <Arduino.h>

void touchInit();
void touchSetRotation(bool rotated180);
bool touchRead(bool rotated180, uint16_t& xOut, uint16_t& yOut);
