#include "ui_keyboard.h"

enum class KbPage : uint8_t { LOWER = 0, UPPER = 1, SYMBOLS = 2 };

static String s_title;
static String s_value;
static bool s_isPassword = false;
static bool s_maskText = true;
static size_t s_maxLen = 64;
static KbPage s_page = KbPage::LOWER;

static const char* ROW0_LOWER = "qwertyuiop";
static const char* ROW1_LOWER = "asdfghjkl";
static const char* ROW2_LOWER = "zxcvbnm";

static const char* ROW0_UPPER = "QWERTYUIOP";
static const char* ROW1_UPPER = "ASDFGHJKL";
static const char* ROW2_UPPER = "ZXCVBNM";

static const char* ROW0_SYM = "1234567890";
static const char* ROW1_SYM = "@#$%&*-+=";
static const char* ROW2_SYM = "!?.:_/\\";

static void drawInputBar(TFT_eSPI& tft) {
  tft.fillRect(0, 0, 320, 56, TFT_NAVY);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_CYAN, TFT_NAVY);
  tft.drawString(s_title, 8, 4, 2);

  tft.fillRoundRect(6, 22, 248, 28, 4, TFT_BLACK);
  tft.drawRoundRect(6, 22, 248, 28, 4, TFT_DARKGREY);

  String shown;
  if (s_isPassword && s_maskText) {
    for (size_t i = 0; i < s_value.length(); i++) shown += '*';
  } else {
    shown = s_value;
  }
  if (shown.length() > 24) shown = shown.substring(shown.length() - 24);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(shown, 12, 28, 2);

  if (s_isPassword) {
    tft.fillRoundRect(260, 22, 54, 28, 4, s_maskText ? TFT_DARKGREY : TFT_BLUE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE);
    tft.drawString(s_maskText ? "SHOW" : "HIDE", 287, 36, 1);
  }
}

static void drawKey(TFT_eSPI& tft, int x, int y, int w, int h, const char* lbl, uint16_t bg) {
  tft.fillRoundRect(x, y, w, h, 4, bg);
  tft.drawRoundRect(x, y, w, h, 4, TFT_DARKGREY);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, bg);
  tft.drawString(lbl, x + w / 2, y + h / 2, 2);
}

static void drawKeyboardBody(TFT_eSPI& tft) {
  tft.fillRect(0, 56, 320, 184, 0x10A2);

  const char* r0 = (s_page == KbPage::LOWER) ? ROW0_LOWER : (s_page == KbPage::UPPER ? ROW0_UPPER : ROW0_SYM);
  const char* r1 = (s_page == KbPage::LOWER) ? ROW1_LOWER : (s_page == KbPage::UPPER ? ROW1_UPPER : ROW1_SYM);
  const char* r2 = (s_page == KbPage::LOWER) ? ROW2_LOWER : (s_page == KbPage::UPPER ? ROW2_UPPER : ROW2_SYM);

  char ch[2] = {0, 0};
  // Row 0: 10 keys, y=60, h=40
  for (int i = 0; i < 10; i++) {
    ch[0] = r0[i];
    drawKey(tft, 2 + i * 32, 60, 29, 38, ch, 0x2124);
  }
  // Row 1: 9 keys, y=104, h=38
  for (int i = 0; i < 9; i++) {
    ch[0] = r1[i];
    drawKey(tft, 18 + i * 32, 104, 29, 38, ch, 0x2124);
  }
  // Row 2: Shift + 7 keys + Bksp, y=148, h=38
  drawKey(tft, 2, 148, 44, 38, (s_page == KbPage::UPPER) ? "abc" : "ABC", TFT_BLUE);
  for (int i = 0; i < 7; i++) {
    ch[0] = r2[i];
    drawKey(tft, 48 + i * 32, 148, 29, 38, ch, 0x2124);
  }
  drawKey(tft, 274, 148, 44, 38, "DEL", TFT_MAROON);

  // Row 3: 123 + Space + Cancel + OK, y=192, h=42
  drawKey(tft, 2, 192, 54, 42, (s_page == KbPage::SYMBOLS) ? "abc" : "123", TFT_DARKGREY);
  drawKey(tft, 60, 192, 114, 42, "SPACE", 0x2124);
  drawKey(tft, 178, 192, 68, 42, "CANCEL", TFT_RED);
  drawKey(tft, 250, 192, 68, 42, "OK", TFT_DARKGREEN);
}

void keyboardOpen(TFT_eSPI& tft, const char* title, const char* initialValue, bool isPassword, size_t maxLen) {
  s_title = title ? title : "Input";
  s_value = initialValue ? initialValue : "";
  s_isPassword = isPassword;
  s_maskText = isPassword;
  s_maxLen = maxLen;
  s_page = KbPage::LOWER;
  drawInputBar(tft);
  drawKeyboardBody(tft);
}

KeyboardResult keyboardHandleTouch(TFT_eSPI& tft, uint16_t tx, uint16_t ty) {
  // Show/Hide password button
  if (s_isPassword && tx >= 260 && ty >= 20 && ty <= 52) {
    s_maskText = !s_maskText;
    drawInputBar(tft);
    return KeyboardResult::NONE;
  }

  const char* r0 = (s_page == KbPage::LOWER) ? ROW0_LOWER : (s_page == KbPage::UPPER ? ROW0_UPPER : ROW0_SYM);
  const char* r1 = (s_page == KbPage::LOWER) ? ROW1_LOWER : (s_page == KbPage::UPPER ? ROW1_UPPER : ROW1_SYM);
  const char* r2 = (s_page == KbPage::LOWER) ? ROW2_LOWER : (s_page == KbPage::UPPER ? ROW2_UPPER : ROW2_SYM);

  // Row 0
  if (ty >= 58 && ty <= 100) {
    int idx = tx / 32;
    if (idx >= 0 && idx < 10 && s_value.length() < s_maxLen) {
      s_value += r0[idx];
      drawInputBar(tft);
    }
    return KeyboardResult::NONE;
  }

  // Row 1
  if (ty >= 102 && ty <= 144) {
    int idx = (static_cast<int>(tx) - 16) / 32;
    if (idx >= 0 && idx < 9 && s_value.length() < s_maxLen) {
      s_value += r1[idx];
      drawInputBar(tft);
    }
    return KeyboardResult::NONE;
  }

  // Row 2
  if (ty >= 146 && ty <= 188) {
    if (tx < 46) {
      s_page = (s_page == KbPage::UPPER) ? KbPage::LOWER : KbPage::UPPER;
      drawKeyboardBody(tft);
    } else if (tx >= 272) {
      if (s_value.length() > 0) {
        s_value.remove(s_value.length() - 1);
        drawInputBar(tft);
      }
    } else {
      int idx = (static_cast<int>(tx) - 48) / 32;
      if (idx >= 0 && idx < 7 && s_value.length() < s_maxLen) {
        s_value += r2[idx];
        drawInputBar(tft);
      }
    }
    return KeyboardResult::NONE;
  }

  // Row 3
  if (ty >= 190) {
    if (tx < 58) {
      s_page = (s_page == KbPage::SYMBOLS) ? KbPage::LOWER : KbPage::SYMBOLS;
      drawKeyboardBody(tft);
    } else if (tx < 176) {
      if (s_value.length() < s_maxLen) {
        s_value += ' ';
        drawInputBar(tft);
      }
    } else if (tx < 248) {
      return KeyboardResult::CANCELLED;
    } else {
      return KeyboardResult::DONE;
    }
  }

  return KeyboardResult::NONE;
}

const String& keyboardGetValue() {
  return s_value;
}
