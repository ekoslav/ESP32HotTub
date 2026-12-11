#include "safety.h"
#include "relays.h"
#include "buzzer.h"
#include "storage.h"
#include "logger.h"

static uint32_t s_lastSafetyCheckMs = 0;
static uint32_t s_lowFlowStartMs = 0;
static uint32_t s_lastOverheatBlinkMs = 0;

void safetyInit(const AppConfig& cfg, SystemState& state) {
  state.activeFaults = cfg.latchedFaults;
  state.overheat = (cfg.latchedFaults & (FaultMask::WATER_OVERHEAT | FaultMask::OUTLET_HILIMIT)) != 0;
  s_lastSafetyCheckMs = 0;
  s_lowFlowStartMs = 0;
  s_lastOverheatBlinkMs = 0;
}

bool safetyHasCriticalFault(const SystemState& state) {
  return state.activeFaults != FaultMask::NONE;
}

void safetyTriggerFault(uint16_t faultBit, SystemState& state, AppConfig& cfg) {
  bool isNew = (state.activeFaults & faultBit) == 0;
  state.activeFaults |= faultBit;
  relaysEmergencyHeaterOff(state);

  if (faultBit & (FaultMask::WATER_OVERHEAT | FaultMask::OUTLET_HILIMIT)) {
    state.overheat = true;
    state.demand.autoOverheatPump1 = true;
  }

  if (isNew) {
    logMessage(LogLevel::EMERGENCY, "Safety fault triggered: %s", safetyFaultToString(faultBit).c_str());
    // Persist critical thermal/flow faults across unexpected power cycles
    uint16_t persistMask = faultBit & (FaultMask::WATER_OVERHEAT | FaultMask::OUTLET_HILIMIT | FaultMask::LOW_FLOW_DELTA);
    if (persistMask != 0 && (cfg.latchedFaults & persistMask) != persistMask) {
      cfg.latchedFaults |= persistMask;
      storageSaveConfig(cfg);
    }
  }
}

bool safetyClearFaults(SystemState& state, AppConfig& cfg) {
  // Verify live conditions are currently safe before clearing
  if (!state.sensors.sensor1Valid || !state.sensors.sensor2Valid) {
    logMessage(LogLevel::WARN, "Cannot clear fault: sensor still invalid");
    return false;
  }
  if (state.sensors.instTemp1 > SAFETY_WATER_OVERHEAT_CLEAR_C) {
    logMessage(LogLevel::WARN, "Cannot clear fault: water temp %.1f C > %.1f C",
               state.sensors.instTemp1, SAFETY_WATER_OVERHEAT_CLEAR_C);
    return false;
  }
  if (state.sensors.instTemp2 > SAFETY_OUTLET_HILIMIT_CLEAR_C) {
    logMessage(LogLevel::WARN, "Cannot clear fault: outlet temp %.1f C > %.1f C",
               state.sensors.instTemp2, SAFETY_OUTLET_HILIMIT_CLEAR_C);
    return false;
  }

  state.activeFaults = FaultMask::NONE;
  state.overheat = false;
  state.demand.autoOverheatPump1 = false;
  state.demand.overheatLightBlink = false;
  s_lowFlowStartMs = 0;

  if (cfg.latchedFaults != FaultMask::NONE) {
    cfg.latchedFaults = FaultMask::NONE;
    storageSaveConfig(cfg);
  }
  logMessage(LogLevel::INFO, "All safety faults cleared");
  return true;
}

void safetyUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state) {
  if (s_lastSafetyCheckMs != 0 && (nowMs - s_lastSafetyCheckMs < SENSOR_SAMPLE_INTERVAL_MS)) {
    return;
  }
  s_lastSafetyCheckMs = nowMs;

  // 1. Sensor validity checks
  if (!state.sensors.sensor1Valid) {
    safetyTriggerFault(FaultMask::SENSOR1_FAULT, state, cfg);
  } else {
    state.activeFaults &= ~FaultMask::SENSOR1_FAULT;
  }

  if (!state.sensors.sensor2Valid) {
    safetyTriggerFault(FaultMask::SENSOR2_FAULT, state, cfg);
  } else {
    state.activeFaults &= ~FaultMask::SENSOR2_FAULT;
  }

  // 2. Water overheat check (Sensor 1)
  if (state.sensors.sensor1Valid && state.sensors.instTemp1 > SAFETY_WATER_OVERHEAT_C) {
    safetyTriggerFault(FaultMask::WATER_OVERHEAT, state, cfg);
  }

  // 3. Heater outlet hi-limit check (Sensor 2)
  if (state.sensors.sensor2Valid && state.sensors.instTemp2 > SAFETY_OUTLET_HILIMIT_C) {
    safetyTriggerFault(FaultMask::OUTLET_HILIMIT, state, cfg);
  }

  // 4. Low-flow / dry-fire delta check while actively heating
  if (state.heaterState == HeaterState::HEATING &&
      state.sensors.sensor1Valid && state.sensors.sensor2Valid) {
    float instDelta = state.sensors.instTemp2 - state.sensors.instTemp1;
    if (instDelta > SAFETY_LOW_FLOW_DELTA_C) {
      if (s_lowFlowStartMs == 0) {
        s_lowFlowStartMs = nowMs;
      } else if (nowMs - s_lowFlowStartMs >= SAFETY_LOW_FLOW_GRACE_MS) {
        safetyTriggerFault(FaultMask::LOW_FLOW_DELTA, state, cfg);
      }
    } else {
      s_lowFlowStartMs = 0;
    }
  } else {
    s_lowFlowStartMs = 0;
  }

  // 5. Overheat cooling pump & light/buzzer alarm cadence
  if (state.overheat) {
    bool stillHot = (state.sensors.sensor1Valid && state.sensors.instTemp1 > SAFETY_WATER_OVERHEAT_CLEAR_C) ||
                    (state.sensors.sensor2Valid && state.sensors.instTemp2 > SAFETY_OUTLET_HILIMIT_CLEAR_C);
    state.demand.autoOverheatPump1 = stillHot;
    if (nowMs - s_lastOverheatBlinkMs >= OVERHEAT_BLINK_INTERVAL_MS) {
      s_lastOverheatBlinkMs = nowMs;
      state.demand.overheatLightBlink = !state.demand.overheatLightBlink;
      buzzerPlayAlarmPulse();
    }
  } else {
    state.demand.autoOverheatPump1 = false;
    state.demand.overheatLightBlink = false;
  }

  // 6. Freeze protection (non-lockout automatic circulation)
  if (state.sensors.sensor1Valid) {
    if (!state.freezing && state.sensors.avgTemp1 <= SAFETY_FREEZE_ON_C) {
      state.freezing = true;
      logMessage(LogLevel::WARN, "Freeze protection ACTIVE (%.1f C)", state.sensors.avgTemp1);
    } else if (state.freezing && state.sensors.avgTemp1 >= SAFETY_FREEZE_OFF_C) {
      state.freezing = false;
      logMessage(LogLevel::INFO, "Freeze protection cleared (%.1f C)", state.sensors.avgTemp1);
    }
  }
  state.demand.autoFreezePump1 = state.freezing;
}

String safetyFaultToString(uint16_t faultMask) {
  if (faultMask == FaultMask::NONE) return "NONE";
  String out;
  auto append = [&](const char* label) {
    if (!out.isEmpty()) out += '|';
    out += label;
  };
  if (faultMask & FaultMask::SENSOR1_FAULT)   append("SENSOR1_FAULT");
  if (faultMask & FaultMask::SENSOR2_FAULT)   append("SENSOR2_FAULT");
  if (faultMask & FaultMask::WATER_OVERHEAT)  append("WATER_OVERHEAT");
  if (faultMask & FaultMask::OUTLET_HILIMIT)  append("OUTLET_HILIMIT");
  if (faultMask & FaultMask::LOW_FLOW_DELTA)  append("LOW_FLOW_DELTA");
  if (faultMask & FaultMask::RELAY_INTERLOCK) append("RELAY_INTERLOCK");
  return out;
}
