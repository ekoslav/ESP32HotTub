#include "sensors.h"
#include "pins.h"
#include "logger.h"
#include <math.h>

static uint32_t s_lastSampleMs = 0;
static float s_sum1 = 0.0f;
static float s_sum2 = 0.0f;
static uint16_t s_validCount1 = 0;
static uint16_t s_validCount2 = 0;
static uint16_t s_tickCount = 0;

static void sortSamples(uint32_t* arr, size_t n) {
  for (size_t i = 1; i < n; i++) {
    uint32_t key = arr[i];
    size_t j = i;
    while (j > 0 && arr[j - 1] > key) {
      arr[j] = arr[j - 1];
      j--;
    }
    arr[j] = key;
  }
}

void sensorsInit() {
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_TEMP_SENSOR_1, ADC_11db);
  analogSetPinAttenuation(PIN_TEMP_SENSOR_2, ADC_11db);
  s_lastSampleMs = 0;
  s_sum1 = 0.0f;
  s_sum2 = 0.0f;
  s_validCount1 = 0;
  s_validCount2 = 0;
  s_tickCount = 0;
}

uint32_t sensorsReadMillivolts(uint8_t pin) {
  uint32_t samples[SENSOR_ADC_SAMPLES];
  for (size_t i = 0; i < SENSOR_ADC_SAMPLES; i++) {
    samples[i] = analogReadMilliVolts(pin);
  }
  sortSamples(samples, SENSOR_ADC_SAMPLES);
  return samples[SENSOR_ADC_SAMPLES / 2];
}

bool sensorsMvToCelsius(uint32_t mv, uint32_t pullupOhms, uint32_t r25Ohms, float offset, float& tempOut) {
  if (mv < SENSOR_MIN_VALID_MV || mv > SENSOR_MAX_VALID_MV || pullupOhms == 0 || r25Ohms == 0) {
    return false;
  }
  float voltageRatio = static_cast<float>(mv) / (SENSOR_VREF_MV - static_cast<float>(mv));
  if (voltageRatio <= 0.0f) {
    return false;
  }
  float resistance = static_cast<float>(pullupOhms) * voltageRatio;
  if (resistance <= 0.0f) {
    return false;
  }
  float invT = (logf(resistance / static_cast<float>(r25Ohms)) / NTC_BETA_COEFFICIENT) +
               (1.0f / NTC_NOMINAL_TEMP_K);
  if (invT <= 0.0f) {
    return false;
  }
  float tempC = (1.0f / invT) - 273.15f + offset;
  if (isnan(tempC) || isinf(tempC) || tempC < SENSOR_MIN_VALID_C || tempC > SENSOR_MAX_VALID_C) {
    return false;
  }
  tempOut = tempC;
  return true;
}

void sensorsUpdate(uint32_t nowMs, const AppConfig& cfg, SensorData& out) {
  if (s_lastSampleMs != 0 && (nowMs - s_lastSampleMs < SENSOR_SAMPLE_INTERVAL_MS)) {
    return;
  }
  s_lastSampleMs = nowMs;

  if (out.simTempEnabled) {
    out.sensor1Valid = !out.simFault1;
    out.sensor2Valid = !out.simFault2;
    out.instTemp1 = out.simFault1 ? -273.15f : out.simTemp1;
    out.instTemp2 = out.simFault2 ? -273.15f : out.simTemp2;
    out.avgTemp1 = out.instTemp1;
    out.avgTemp2 = out.instTemp2;
    out.delta = (out.sensor1Valid && out.sensor2Valid) ? (out.avgTemp2 - out.avgTemp1) : 0.0f;
    return;
  }

  out.rawMv1 = sensorsReadMillivolts(PIN_TEMP_SENSOR_1);
  out.rawMv2 = sensorsReadMillivolts(PIN_TEMP_SENSOR_2);

  float t1 = 0.0f;
  float t2 = 0.0f;
  bool v1 = !out.simFault1 && sensorsMvToCelsius(out.rawMv1, cfg.pullupOhms, cfg.sensor1R25Ohms, cfg.sensor1Offset, t1);
  bool v2 = !out.simFault2 && sensorsMvToCelsius(out.rawMv2, cfg.pullupOhms, cfg.sensor2R25Ohms, cfg.sensor2Offset, t2);

  out.sensor1Valid = v1;
  out.sensor2Valid = v2;
  out.instTemp1 = v1 ? t1 : -273.15f;
  out.instTemp2 = v2 ? t2 : -273.15f;

  if (!v1) {
    out.avgTemp1 = -273.15f;
    s_sum1 = 0.0f;
    s_validCount1 = 0;
  } else if (out.avgTemp1 <= -100.0f || (out.avgTemp1 == 0.0f && s_validCount1 == 0)) {
    out.avgTemp1 = t1;
  }

  if (!v2) {
    out.avgTemp2 = -273.15f;
    s_sum2 = 0.0f;
    s_validCount2 = 0;
  } else if (out.avgTemp2 <= -100.0f || (out.avgTemp2 == 0.0f && s_validCount2 == 0)) {
    out.avgTemp2 = t2;
  }

  if (v1) {
    s_sum1 += t1;
    s_validCount1++;
  }
  if (v2) {
    s_sum2 += t2;
    s_validCount2++;
  }
  s_tickCount++;

  if (s_tickCount >= SENSOR_AVG_WINDOW_SAMPLES) {
    if (s_validCount1 > 0) {
      out.avgTemp1 = s_sum1 / static_cast<float>(s_validCount1);
    }
    if (s_validCount2 > 0) {
      out.avgTemp2 = s_sum2 / static_cast<float>(s_validCount2);
    }
    s_sum1 = 0.0f;
    s_sum2 = 0.0f;
    s_validCount1 = 0;
    s_validCount2 = 0;
    s_tickCount = 0;
  }

  out.delta = (out.sensor1Valid && out.sensor2Valid) ? (out.avgTemp2 - out.avgTemp1) : 0.0f;
}

bool sensorsCalibrate(uint8_t sensorIndex, float measuredTempC, AppConfig& cfg, SensorData& data) {
  if (measuredTempC < SENSOR_MIN_VALID_C || measuredTempC > SENSOR_MAX_VALID_C) {
    return false;
  }
  uint8_t pin = (sensorIndex == 1) ? PIN_TEMP_SENSOR_1 : PIN_TEMP_SENSOR_2;
  uint32_t r25 = (sensorIndex == 1) ? cfg.sensor1R25Ohms : cfg.sensor2R25Ohms;
  uint32_t mv = sensorsReadMillivolts(pin);
  float rawTemp = 0.0f;
  if (!sensorsMvToCelsius(mv, cfg.pullupOhms, r25, 0.0f, rawTemp)) {
    logMessage(LogLevel::ERROR, "Calibration failed: Sensor %u reading invalid (%lu mV)", sensorIndex, mv);
    return false;
  }

  float newOffset = constrain(measuredTempC - rawTemp, SENSOR_OFFSET_MIN_C, SENSOR_OFFSET_MAX_C);
  if (sensorIndex == 1) {
    cfg.sensor1Offset = newOffset;
    data.avgTemp1 = rawTemp + newOffset;
    data.instTemp1 = data.avgTemp1;
  } else {
    cfg.sensor2Offset = newOffset;
    data.avgTemp2 = rawTemp + newOffset;
    data.instTemp2 = data.avgTemp2;
  }
  logMessage(LogLevel::INFO, "Sensor %u offset calibrated to %.2f C", sensorIndex, newOffset);
  return true;
}

void sensorsSetSimulation(bool enable, float t1, float t2, SensorData& data) {
  data.simTempEnabled = enable;
  data.simTemp1 = t1;
  data.simTemp2 = t2;
  if (enable) {
    data.instTemp1 = t1;
    data.instTemp2 = t2;
    data.avgTemp1 = t1;
    data.avgTemp2 = t2;
    data.delta = t2 - t1;
    data.sensor1Valid = !data.simFault1;
    data.sensor2Valid = !data.simFault2;
  }
}

void sensorsSetFaultSimulation(bool fault1, bool fault2, SensorData& data) {
  data.simFault1 = fault1;
  data.simFault2 = fault2;
}
