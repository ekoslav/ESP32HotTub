#pragma once

// Balboa EL2000 Replacement — ESP32-WROOM-32 GPIO Pin Map
// NOTE: GPIO 12 (MTDI) and GPIO 2 are boot strapping pins; external hardware
// must not pull them HIGH during reset.

#define PIN_RELAY_PUMP1_LO     13  // Pump 1 Low Speed (Orange)
#define PIN_RELAY_PUMP1_HI     12  // Pump 1 High Speed (Red)
#define PIN_RELAY_PUMP2        14  // Pump 2 Jets (Green)
#define PIN_RELAY_PUMP3        27  // Pump 3 Jets / Blower (Purple)
#define PIN_RELAY_LIGHT        25  // Spa Light (Brown)
#define PIN_RELAY_HEATER_RED   32  // Heater L1 Relay (Blue)
#define PIN_RELAY_HEATER_BLACK 33  // Heater L2 Relay (Yellow)

#define PIN_SPEAKER             2  // Piezo / Speaker+ (Speaker- to GND)

#define PIN_TEMP_SENSOR_1      36  // Inlet / Water NTC (VP / ADC1_CH0)
#define PIN_TEMP_SENSOR_2      39  // Outlet / Heater Tube NTC (VN / ADC1_CH3)
#define PIN_CT_L1              34  // Optional Split-Core CT L1 (ADC1_CH6)
#define PIN_CT_L2              35  // Optional Split-Core CT L2 (ADC1_CH7)

#define PIN_UART2_RX           16  // Top Controller UART2 RX
#define PIN_UART2_TX           17  // Top Controller UART2 TX

// Relay polarity (Balboa EL2000 driver board uses Active HIGH)
#define RELAY_ACTIVE_LEVEL   HIGH
#define RELAY_INACTIVE_LEVEL LOW
