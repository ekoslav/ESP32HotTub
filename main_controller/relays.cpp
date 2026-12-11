#include "relays.h"
#include "pins.h"
#include "logger.h"

static Pump1Transition s_p1Transition = Pump1Transition::STEADY;
static uint32_t s_p1DeadtimeStartMs = 0;
static uint32_t s_p1RunStartMs = 0;
static bool s_p1Running = false;

static uint32_t s_manualPump1StartMs = 0;
static uint32_t s_manualPump2StartMs = 0;
static uint32_t s_manualPump3StartMs = 0;
static uint32_t s_manualLightStartMs = 0;

static inline void writeRelay(uint8_t pin, bool on) {
  digitalWrite(pin, on ? RELAY_ACTIVE_LEVEL : RELAY_INACTIVE_LEVEL);
}

static bool isPump1ForcedOn(const SystemState& state) {
  return state.demand.autoHeaterPump1 ||
         state.demand.autoOverheatPump1 ||
         state.demand.autoFreezePump1 ||
         state.relayHeaterRed ||
         state.relayHeaterBlack;
}

static Pump1Speed computeDesiredPump1Speed(const SystemState& state) {
  if (state.demand.manualPump1 == Pump1Speed::HIGH_SPEED) {
    return Pump1Speed::HIGH_SPEED;
  }
  if (state.demand.manualPump1 == Pump1Speed::LOW_SPEED ||
      state.demand.autoOverheatPump1 ||
      state.demand.autoHeaterPump1 ||
      state.demand.autoFreezePump1 ||
      state.demand.autoFilterPump1 ||
      state.demand.autoPollPump1) {
    return Pump1Speed::LOW_SPEED;
  }
  return Pump1Speed::OFF;
}

void relaysInit() {
  const uint8_t pins[] = {
    PIN_RELAY_PUMP1_LO, PIN_RELAY_PUMP1_HI,
    PIN_RELAY_PUMP2, PIN_RELAY_PUMP3,
    PIN_RELAY_LIGHT,
    PIN_RELAY_HEATER_RED, PIN_RELAY_HEATER_BLACK
  };
  for (uint8_t p : pins) {
    pinMode(p, OUTPUT);
    writeRelay(p, false);
  }
  s_p1Transition = Pump1Transition::STEADY;
  s_p1Running = false;
}

void relaysEmergencyHeaterOff(SystemState& state) {
  state.demand.heaterEnergize = false;
  state.relayHeaterRed = false;
  state.relayHeaterBlack = false;
  writeRelay(PIN_RELAY_HEATER_RED, false);
  writeRelay(PIN_RELAY_HEATER_BLACK, false);
}

void relaysAllOff(SystemState& state) {
  relaysEmergencyHeaterOff(state);
  state.demand = RelayDemand{};
  state.relayPump1Lo = false;
  state.relayPump1Hi = false;
  state.relayPump2 = false;
  state.relayPump3 = false;
  state.relayLight = false;
  writeRelay(PIN_RELAY_PUMP1_LO, false);
  writeRelay(PIN_RELAY_PUMP1_HI, false);
  writeRelay(PIN_RELAY_PUMP2, false);
  writeRelay(PIN_RELAY_PUMP3, false);
  writeRelay(PIN_RELAY_LIGHT, false);
  s_p1Transition = Pump1Transition::STEADY;
  s_p1Running = false;
}

void relaysCyclePump1(SystemState& state) {
  bool lockedOn = isPump1ForcedOn(state);
  Pump1Speed cur = relaysGetPump1Speed(state);
  Pump1Speed next = Pump1Speed::OFF;

  if (lockedOn) {
    next = (cur == Pump1Speed::LOW_SPEED) ? Pump1Speed::HIGH_SPEED : Pump1Speed::LOW_SPEED;
  } else {
    if (cur == Pump1Speed::OFF) next = Pump1Speed::LOW_SPEED;
    else if (cur == Pump1Speed::LOW_SPEED) next = Pump1Speed::HIGH_SPEED;
    else next = Pump1Speed::OFF;
  }
  relaysSetManualPump1(next, state);
}

bool relaysSetManualPump1(Pump1Speed speed, SystemState& state) {
  if (speed == Pump1Speed::OFF && isPump1ForcedOn(state)) {
    logMessage(LogLevel::WARN, "Cannot turn Pump 1 OFF while heater/safety requires flow");
    return false;
  }
  state.demand.manualPump1 = speed;
  s_manualPump1StartMs = (speed != Pump1Speed::OFF) ? millis() : 0;
  return true;
}

void relaysSetManualPump2(bool on, SystemState& state) {
  state.demand.manualPump2 = on;
  s_manualPump2StartMs = on ? millis() : 0;
}

void relaysSetManualPump3(bool on, SystemState& state) {
  state.demand.manualPump3 = on;
  s_manualPump3StartMs = on ? millis() : 0;
}

void relaysSetManualLight(bool on, SystemState& state) {
  state.demand.manualLight = on;
  s_manualLightStartMs = on ? millis() : 0;
}

Pump1Speed relaysGetPump1Speed(const SystemState& state) {
  if (state.relayPump1Hi) return Pump1Speed::HIGH_SPEED;
  if (state.relayPump1Lo) return Pump1Speed::LOW_SPEED;
  return Pump1Speed::OFF;
}

uint32_t relaysGetPump1RunMs(uint32_t nowMs) {
  if (!s_p1Running) return 0;
  return nowMs - s_p1RunStartMs;
}

void relaysUpdate(uint32_t nowMs, SystemState& state, const AppConfig& cfg) {
  // Manual auto-shutoff timers
  if (cfg.manualPumpTimeoutMin > 0) {
    uint32_t timeoutMs = static_cast<uint32_t>(cfg.manualPumpTimeoutMin) * 60000UL;
    if (state.demand.manualPump1 == Pump1Speed::HIGH_SPEED && s_manualPump1StartMs > 0 &&
        (nowMs - s_manualPump1StartMs >= timeoutMs)) {
      state.demand.manualPump1 = Pump1Speed::OFF;
      s_manualPump1StartMs = 0;
    }
    if (state.demand.manualPump2 && s_manualPump2StartMs > 0 && (nowMs - s_manualPump2StartMs >= timeoutMs)) {
      state.demand.manualPump2 = false;
      s_manualPump2StartMs = 0;
    }
    if (state.demand.manualPump3 && s_manualPump3StartMs > 0 && (nowMs - s_manualPump3StartMs >= timeoutMs)) {
      state.demand.manualPump3 = false;
      s_manualPump3StartMs = 0;
    }
  }
  if (cfg.manualLightTimeoutMin > 0 && state.demand.manualLight && s_manualLightStartMs > 0) {
    uint32_t lightTimeoutMs = static_cast<uint32_t>(cfg.manualLightTimeoutMin) * 60000UL;
    if (nowMs - s_manualLightStartMs >= lightTimeoutMs) {
      state.demand.manualLight = false;
      s_manualLightStartMs = 0;
    }
  }

  // Pump 1 arbitration with 200ms break-before-make dead-time
  Pump1Speed desired = computeDesiredPump1Speed(state);
  Pump1Speed physical = relaysGetPump1Speed(state);

  if (s_p1Transition != Pump1Transition::STEADY) {
    state.relayPump1Lo = false;
    state.relayPump1Hi = false;
    writeRelay(PIN_RELAY_PUMP1_LO, false);
    writeRelay(PIN_RELAY_PUMP1_HI, false);

    if (nowMs - s_p1DeadtimeStartMs >= PUMP1_DEADTIME_MS) {
      if (s_p1Transition == Pump1Transition::DEADTIME_TO_HIGH && desired == Pump1Speed::HIGH_SPEED) {
        state.relayPump1Hi = true;
        writeRelay(PIN_RELAY_PUMP1_HI, true);
      } else if (desired != Pump1Speed::OFF) {
        state.relayPump1Lo = true;
        writeRelay(PIN_RELAY_PUMP1_LO, true);
      }
      s_p1Transition = Pump1Transition::STEADY;
    }
  } else if (desired != physical) {
    if ((physical == Pump1Speed::LOW_SPEED && desired == Pump1Speed::HIGH_SPEED) ||
        (physical == Pump1Speed::HIGH_SPEED && desired == Pump1Speed::LOW_SPEED)) {
      // Break-before-make between windings
      state.relayPump1Lo = false;
      state.relayPump1Hi = false;
      writeRelay(PIN_RELAY_PUMP1_LO, false);
      writeRelay(PIN_RELAY_PUMP1_HI, false);
      s_p1Transition = (desired == Pump1Speed::HIGH_SPEED)
                           ? Pump1Transition::DEADTIME_TO_HIGH
                           : Pump1Transition::DEADTIME_TO_LOW;
      s_p1DeadtimeStartMs = nowMs;
    } else {
      state.relayPump1Lo = (desired == Pump1Speed::LOW_SPEED);
      state.relayPump1Hi = (desired == Pump1Speed::HIGH_SPEED);
      writeRelay(PIN_RELAY_PUMP1_LO, state.relayPump1Lo);
      writeRelay(PIN_RELAY_PUMP1_HI, state.relayPump1Hi);
    }
  }

  bool nowRunning = state.relayPump1Lo || state.relayPump1Hi;
  if (nowRunning && !s_p1Running) {
    s_p1RunStartMs = nowMs;
  } else if (!nowRunning && s_p1Transition == Pump1Transition::STEADY) {
    s_p1RunStartMs = 0;
  }
  s_p1Running = nowRunning || (s_p1Transition != Pump1Transition::STEADY);

  // Pump 2 & Pump 3
  state.relayPump2 = state.demand.manualPump2 || state.demand.autoFreezePump2 || state.demand.autoPollPump2;
  state.relayPump3 = state.demand.manualPump3 || state.demand.autoFreezePump3 || state.demand.autoPollPump3;
  writeRelay(PIN_RELAY_PUMP2, state.relayPump2);
  writeRelay(PIN_RELAY_PUMP3, state.relayPump3);

  // Light (overheat blink overrides manual light cleanly without overwriting manualLight)
  state.relayLight = state.overheat ? state.demand.overheatLightBlink : state.demand.manualLight;
  writeRelay(PIN_RELAY_LIGHT, state.relayLight);

  // Heater relays (interlocked: only energize if Pump 1 is actually running and not in dead-time)
  bool heaterAllowed = state.demand.heaterEnergize && (state.relayPump1Lo || state.relayPump1Hi);
  if (state.demand.heaterEnergize && !heaterAllowed && s_p1Transition == Pump1Transition::STEADY) {
    relaysEmergencyHeaterOff(state);
  } else {
    state.relayHeaterRed = heaterAllowed;
    state.relayHeaterBlack = heaterAllowed;
    writeRelay(PIN_RELAY_HEATER_RED, heaterAllowed);
    writeRelay(PIN_RELAY_HEATER_BLACK, heaterAllowed);
  }
}
