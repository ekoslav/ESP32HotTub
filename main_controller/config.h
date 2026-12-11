#pragma once

#include <Arduino.h>

// Firmware identification (HTC_YYYYMMDDHHMM)
#define FIRMWARE_VERSION "HTC_202612110808"

// Serial baud rates
#define USB_SERIAL_BAUD 115200
#define TOP_UART_BAUD 115200

// Watchdog timeout (ms)
#define WDT_TIMEOUT_MS 10000

// Logger ring buffer size (bytes)
#define LOG_RING_BUFFER_SIZE 4096

// Temperature sensor & NTC parameters
#define SENSOR_SAMPLE_INTERVAL_MS 500
#define SENSOR_AVG_WINDOW_SAMPLES 20  // 20 * 500ms = 10 seconds
#define SENSOR_ADC_SAMPLES 9          // Median of 9 samples per tick
#define NTC_SERIES_RESISTOR_OHM 10000.0f
#define NTC_NOMINAL_RESISTANCE_OHM 10000.0f
#define NTC_BETA_COEFFICIENT 3950.0f
#define NTC_NOMINAL_TEMP_K 298.15f
#define SENSOR_VREF_MV 3300.0f
#define SENSOR_MIN_VALID_MV 50
#define SENSOR_MAX_VALID_MV 3200
#define SENSOR_MIN_VALID_C -10.0f
#define SENSOR_MAX_VALID_C 85.0f
#define SENSOR_OFFSET_MIN_C -10.0f
#define SENSOR_OFFSET_MAX_C 10.0f

// Target temperature & heating envelope bounds
#define TARGET_TEMP_MIN_C 10.0f
#define TARGET_TEMP_MAX_C 41.0f
#define TARGET_TEMP_DEFAULT_C 38.0f
#define HEAT_ON_OFFSET_MIN_C 0.2f
#define HEAT_ON_OFFSET_MAX_C 3.0f
#define HEAT_ON_OFFSET_DEFAULT_C 1.0f
#define HEAT_OFF_OFFSET_MIN_C 0.0f
#define HEAT_OFF_OFFSET_MAX_C 1.5f
#define HEAT_OFF_OFFSET_DEFAULT_C 0.5f

// Safety thresholds
#define SAFETY_WATER_OVERHEAT_C 44.0f
#define SAFETY_WATER_OVERHEAT_CLEAR_C 42.0f
#define SAFETY_OUTLET_HILIMIT_C 48.0f
#define SAFETY_OUTLET_HILIMIT_CLEAR_C 44.0f
#define SAFETY_LOW_FLOW_DELTA_C 6.0f
#define SAFETY_LOW_FLOW_GRACE_MS 5000
#define SAFETY_FREEZE_ON_C 4.0f
#define SAFETY_FREEZE_OFF_C 8.0f

// Pump & heater timings (ms)
#define PUMP1_DEADTIME_MS 200
#define PUMP_POLL_INTERVAL_MS (30UL * 60UL * 1000UL)
#define PUMP_POLL_DURATION_MS (30UL * 1000UL)
#define PUMP23_POLL_INTERVAL_MS (60UL * 60UL * 1000UL)
#define PUMP23_POLL_DURATION_MS (15UL * 1000UL)
#define HEATER_PRE_PURGE_MS 10000
#define HEATER_COOLDOWN_MS 30000
#define OVERHEAT_BLINK_INTERVAL_MS 2000

// Networking & ESP-NOW limits
#define WIFI_CONNECT_TIMEOUT_MS 30000
#define WIFI_RETRY_INTERVAL_MS 300000
#define STATUS_BROADCAST_INTERVAL_MS 10000
#define MAX_ESPNOW_PEERS 10
#define DEFAULT_TIMEZONE "America/Toronto"
#define DEFAULT_OTA_BASE_URL "http://hottub.automation.itwizard.ca/firmware/hottub/"
#define DEFAULT_AP_PASSWORD "admin1234"
