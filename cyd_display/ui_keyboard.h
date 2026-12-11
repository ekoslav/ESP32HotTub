#pragma once

#include <TFT_eSPI.h>

enum class KeyboardResult : uint8_t {
  NONE = 0,
  DONE = 1,
  CANCELLED = 2
};

void keyboardOpen(TFT_eSPI& tft, const char* title, const char* initialValue, bool isPassword, size_t maxLen);
KeyboardResult keyboardHandleTouch(TFT_eSPI& tft, uint16_t tx, uint16_t ty);
const String& keyboardGetValue();
