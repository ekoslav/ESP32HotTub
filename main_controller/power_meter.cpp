#include "power_meter.h"
#include "pins.h"
#include <math.h>

static uint32_t s_lastUpdateMs = 0;

void powerMeterInit() {
  analogSetPinAttenuation(PIN_CT_L1, ADC_11db);
  analogSetPinAttenuation(PIN_CT_L2, ADC_11db);
}

static float measureCtRmsAmps(uint8_t pin, float ampsPerVolt) {
  static constexpr int SAMPLES = 34;          // ~1 full 60 Hz cycle (16.67 ms)
  static constexpr uint32_t PERIOD_US = 490;  // 34 * 490 us ~= 16.66 ms

  uint32_t vals[SAMPLES];
  uint32_t sum = 0;
  for (int i = 0; i < SAMPLES; i++) {
    uint32_t t0 = micros();
    vals[i] = analogReadMilliVolts(pin);
    sum += vals[i];
    while ((micros() - t0) < PERIOD_US) {
      // Wait for uniform AC cycle spacing
    }
  }

  float mean = static_cast<float>(sum) / SAMPLES;
  double sqSum = 0.0;
  for (int i = 0; i < SAMPLES; i++) {
    float d = static_cast<float>(vals[i]) - mean;
    sqSum += static_cast<double>(d) * static_cast<double>(d);
  }
  float vRmsMv = sqrtf(static_cast<float>(sqSum / SAMPLES));
  if (vRmsMv < 6.0f) return 0.0f;  // Suppress ADC noise floor at 0 A
  return (vRmsMv / 1000.0f) * ampsPerVolt;
}

void powerMeterUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state) {
  uint32_t intervalMs = (cfg.powerMode == PowerMode::MEASURED_CT) ? 2000 : 500;
  if (s_lastUpdateMs != 0 && (nowMs - s_lastUpdateMs < intervalMs)) return;
  s_lastUpdateMs = nowMs;

  if (cfg.powerMode == PowerMode::MEASURED_CT) {
    state.ampsL1 = measureCtRmsAmps(PIN_CT_L1, cfg.ctAmpsPerVolt);
    state.ampsL2 = measureCtRmsAmps(PIN_CT_L2, cfg.ctAmpsPerVolt);
    state.powerWatts = cfg.lineVoltage * (state.ampsL1 + state.ampsL2);
  } else {
    float w = static_cast<float>(cfg.idleWatts);
    if (state.relayHeaterRed && state.relayHeaterBlack) w += cfg.heaterWatts;
    if (state.relayPump1Hi) w += cfg.pump1HighWatts;
    else if (state.relayPump1Lo) w += cfg.pump1LowWatts;
    if (state.relayPump2) w += cfg.pump2Watts;
    if (state.relayPump3) w += cfg.pump3Watts;
    if (state.relayLight) w += cfg.lightWatts;
    state.powerWatts = w;
    float denom = (cfg.lineVoltage > 1.0f) ? (2.0f * cfg.lineVoltage) : 240.0f;
    state.ampsL1 = w / denom;
    state.ampsL2 = w / denom;
  }
}
