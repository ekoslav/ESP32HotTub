#include "touch_xpt2046.h"
#include "config.h"

#if defined(BOARD_CYD_32_CAPACITIVE) || defined(BOARD_CYD_S3_28C)
#include <bb_captouch.h>

static BBCapTouch s_bbct;

void touchInit() {
  s_bbct.init(CAP_TOUCH_SDA, CAP_TOUCH_SCL, CAP_TOUCH_RST, CAP_TOUCH_INT);
  s_bbct.setOrientation(90, 240, 320);
}

void touchSetRotation(bool rotated180) {
  s_bbct.setOrientation(rotated180 ? 270 : 90, 240, 320);
}

bool touchRead(bool rotated180, uint16_t& xOut, uint16_t& yOut) {
  (void)rotated180;
  TOUCHINFO ti;
  if (s_bbct.getSamples(&ti) && ti.count > 0) {
    xOut = static_cast<uint16_t>(constrain(static_cast<int>(ti.x[0]), 0, 319));
    yOut = static_cast<uint16_t>(constrain(static_cast<int>(ti.y[0]), 0, 239));
    return true;
  }
  return false;
}

#else
#include <SPI.h>

// ESP32-2432S028R (CYD) XPT2046 pins (separate VSPI bus from TFT HSPI)
static constexpr uint8_t TOUCH_CLK  = 25;
static constexpr uint8_t TOUCH_MISO = 39;
static constexpr uint8_t TOUCH_MOSI = 32;
static constexpr uint8_t TOUCH_CS   = 33;
static constexpr uint8_t TOUCH_IRQ  = 36;

static SPIClass s_touchSpi(VSPI);

static uint16_t readChannel(uint8_t cmd) {
  s_touchSpi.transfer(cmd);
  uint16_t hi = s_touchSpi.transfer(0x00);
  uint16_t lo = s_touchSpi.transfer(0x00);
  return ((hi << 8) | lo) >> 3;
}

void touchInit() {
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);
  pinMode(TOUCH_IRQ, INPUT);
  s_touchSpi.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
}

void touchSetRotation(bool rotated180) {
  (void)rotated180;
}

bool touchRead(bool rotated180, uint16_t& xOut, uint16_t& yOut) {
  s_touchSpi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TOUCH_CS, LOW);

  readChannel(0xB0);  // Dummy read (PD=00 keeps PENIRQ enabled)
  uint16_t z1 = readChannel(0xB0);
  if (z1 < 250) {
    digitalWrite(TOUCH_CS, HIGH);
    s_touchSpi.endTransaction();
    return false;
  }

  uint32_t sumX = 0, sumY = 0;
  for (int i = 0; i < 4; i++) {
    sumX += readChannel(0xD0);  // Vertical (Y)
    sumY += readChannel(0x90);  // Horizontal (X)
  }

  digitalWrite(TOUCH_CS, HIGH);
  s_touchSpi.endTransaction();

  int rawX = static_cast<int>(sumX / 4);
  int rawY = static_cast<int>(sumY / 4);

  // On ESP32-2432S028R landscape (rotation 1): 0x91 is horizontal (X), 0xD1 is vertical (Y)
  int x = map(rawY, 250, 3850, 0, 320);
  int y = map(rawX, 250, 3850, 0, 240);
  x = constrain(x, 0, 319);
  y = constrain(y, 0, 239);

  if (rotated180) {
    x = 319 - x;
    y = 239 - y;
  }

  xOut = static_cast<uint16_t>(x);
  yOut = static_cast<uint16_t>(y);
  return true;
}
#endif
