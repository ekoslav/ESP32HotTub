#include "heater_fsm.h"
#include "relays.h"
#include "safety.h"
#include "storage.h"
#include "logger.h"

static uint32_t s_cooldownStartMs = 0;

void heaterInit(const AppConfig& cfg, SystemState& state) {
  s_cooldownStartMs = 0;
  state.demand.autoHeaterPump1 = false;
  state.demand.heaterEnergize = false;

  if (safetyHasCriticalFault(state)) {
    state.heaterState = HeaterState::FAULT_LOCKOUT;
  } else if (cfg.heaterDisabled) {
    state.heaterState = HeaterState::STATE_DISABLED;
  } else {
    state.heaterState = HeaterState::IDLE;
  }
}

void heaterSetDisabled(bool disabled, AppConfig& cfg, SystemState& state) {
  if (cfg.heaterDisabled == disabled) return;
  cfg.heaterDisabled = disabled;
  storageSaveConfig(cfg);
  logMessage(LogLevel::INFO, "Heater %s", disabled ? "DISABLED" : "ENABLED");

  if (disabled && state.heaterState == HeaterState::HEATING) {
    relaysEmergencyHeaterOff(state);
    state.heaterState = HeaterState::COOLDOWN;
    s_cooldownStartMs = millis();
  } else if (disabled && !safetyHasCriticalFault(state)) {
    state.demand.autoHeaterPump1 = false;
    state.demand.heaterEnergize = false;
    state.heaterState = HeaterState::STATE_DISABLED;
  } else if (!disabled && !safetyHasCriticalFault(state)) {
    state.heaterState = HeaterState::IDLE;
  }
}

void heaterUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state) {
  // Highest priority: safety fault lockout
  if (safetyHasCriticalFault(state)) {
    if (state.heaterState != HeaterState::FAULT_LOCKOUT) {
      relaysEmergencyHeaterOff(state);
      state.demand.autoHeaterPump1 = false;
      state.heaterState = HeaterState::FAULT_LOCKOUT;
      logMessage(LogLevel::EMERGENCY, "Heater entered FAULT_LOCKOUT (%s)",
                 safetyFaultToString(state.activeFaults).c_str());
    }
    return;
  }

  // Disabled state (allow cooldown to finish if we just disabled)
  if (cfg.heaterDisabled && state.heaterState != HeaterState::COOLDOWN) {
    state.demand.autoHeaterPump1 = false;
    state.demand.heaterEnergize = false;
    state.heaterState = HeaterState::STATE_DISABLED;
    return;
  }

  // Freeze protection forces at least 8.0 C target even if Eco/target is lower
  float activeTarget = state.effectiveTargetTemp;
  if (state.freezing && activeTarget < SAFETY_FREEZE_OFF_C) {
    activeTarget = SAFETY_FREEZE_OFF_C;
  }

  float waterTemp = state.sensors.avgTemp1;
  bool wantHeat = waterTemp < (activeTarget - cfg.heatOnOffset);
  bool heatSatisfied = waterTemp >= (activeTarget - cfg.heatOffOffset);

  switch (state.heaterState) {
    case HeaterState::FAULT_LOCKOUT:
      // Fault cleared
      state.heaterState = cfg.heaterDisabled ? HeaterState::STATE_DISABLED : HeaterState::IDLE;
      break;

    case HeaterState::STATE_DISABLED:
      if (!cfg.heaterDisabled) {
        state.heaterState = HeaterState::IDLE;
      }
      break;

    case HeaterState::IDLE:
      state.demand.autoHeaterPump1 = false;
      state.demand.heaterEnergize = false;
      if (wantHeat) {
        state.demand.autoHeaterPump1 = true;
        state.heaterState = HeaterState::PRE_PURGE;
        logMessage(LogLevel::INFO, "Heater PRE_PURGE (T1=%.1f C < %.1f C)",
                   waterTemp, activeTarget - cfg.heatOnOffset);
      }
      break;

    case HeaterState::PRE_PURGE:
      state.demand.autoHeaterPump1 = true;
      state.demand.heaterEnergize = false;
      if (heatSatisfied) {
        state.demand.autoHeaterPump1 = false;
        state.heaterState = HeaterState::IDLE;
      } else if (relaysGetPump1RunMs(nowMs) >= HEATER_PRE_PURGE_MS) {
        state.demand.heaterEnergize = true;
        state.heaterState = HeaterState::HEATING;
        logMessage(LogLevel::INFO, "Heater ON (target=%.1f C)", activeTarget);
      }
      break;

    case HeaterState::HEATING:
      state.demand.autoHeaterPump1 = true;
      state.demand.heaterEnergize = true;
      if (heatSatisfied || cfg.heaterDisabled) {
        relaysEmergencyHeaterOff(state);
        state.heaterState = HeaterState::COOLDOWN;
        s_cooldownStartMs = nowMs;
        logMessage(LogLevel::INFO, "Heater OFF -> 30s COOLDOWN (T1=%.1f C)", waterTemp);
      }
      break;

    case HeaterState::COOLDOWN:
      state.demand.heaterEnergize = false;
      state.demand.autoHeaterPump1 = true;
      if (!cfg.heaterDisabled && wantHeat && relaysGetPump1RunMs(nowMs) >= HEATER_PRE_PURGE_MS) {
        state.demand.heaterEnergize = true;
        state.heaterState = HeaterState::HEATING;
        logMessage(LogLevel::INFO, "Heater resumed from COOLDOWN");
      } else if (nowMs - s_cooldownStartMs >= HEATER_COOLDOWN_MS) {
        state.demand.autoHeaterPump1 = false;
        state.heaterState = cfg.heaterDisabled ? HeaterState::STATE_DISABLED : HeaterState::IDLE;
        logMessage(LogLevel::INFO, "Heater COOLDOWN complete -> %s", heaterStateToString(state.heaterState));
      }
      break;
  }
}

const char* heaterStateToString(HeaterState s) {
  switch (s) {
    case HeaterState::IDLE:           return "IDLE";
    case HeaterState::STATE_DISABLED: return "DISABLED";
    case HeaterState::PRE_PURGE:      return "PRE_PURGE";
    case HeaterState::HEATING:        return "HEATING";
    case HeaterState::COOLDOWN:       return "COOLDOWN";
    case HeaterState::FAULT_LOCKOUT:  return "LOCKOUT";
    default:                          return "UNKNOWN";
  }
}
