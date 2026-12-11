#include "scheduler.h"
#include "logger.h"

struct PumpPollState {
  uint32_t lastOnMs = 0;
  uint32_t startMs = 0;
  bool active = false;
};

static PumpPollState s_pollP1;
static PumpPollState s_pollP2;
static PumpPollState s_pollP3;

static bool updatePumpPoll(uint32_t nowMs, bool isRunning, uint32_t intervalMs, uint32_t durationMs,
                           bool blockedByOther, PumpPollState& ps, const char* logMsg) {
  if (ps.active) {
    if (nowMs - ps.startMs >= durationMs) {
      ps.active = false;
      ps.lastOnMs = nowMs;
      return false;
    }
    return true;
  }
  if (isRunning) {
    ps.lastOnMs = nowMs;
    return false;
  }
  if (!blockedByOther && (nowMs - ps.lastOnMs >= intervalMs)) {
    ps.active = true;
    ps.startMs = nowMs;
    logMessage(LogLevel::INFO, "%s", logMsg);
    return true;
  }
  return false;
}

// Anonymous Gregorian Easter Sunday calculation (returns month 1-12, day 1-31)
static void computeEasterSunday(int year, int& monthOut, int& dayOut) {
  int a = year % 19;
  int b = year / 100;
  int c = year % 100;
  int d = b / 4;
  int e = b % 4;
  int f = (b + 8) / 25;
  int g = (b - f + 1) / 3;
  int h = (19 * a + b - d - g + 15) % 30;
  int i = c / 4;
  int k = c % 4;
  int l = (32 + 2 * e + 2 * i - h - k) % 7;
  int m = (a + 11 * h + 22 * l) / 451;
  monthOut = (h + l - 7 * m + 114) / 31;
  dayOut = ((h + l - 7 * m + 114) % 31) + 1;
}

static int dayOfWeek(int year, int month, int day) {
  // Tomohiko Sakamoto algorithm: 0=Sun..6=Sat
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) year -= 1;
  return (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
}

static bool isWeekendObservedFixedHoliday(int year, int month, int day, int holMonth, int holDay) {
  if (month == holMonth && day == holDay) return true;
  int w = dayOfWeek(year, holMonth, holDay);
  // If fixed holiday falls on Sat -> observed Mon (+2); if Sun -> observed Mon (+1)
  if (w == 6 && month == holMonth && day == holDay + 2) return true;
  if (w == 0 && month == holMonth && day == holDay + 1) return true;
  return false;
}

bool schedulerIsOntarioHoliday(int year, int month, int day, int wday) {
  // New Year's Day (Jan 1)
  if (isWeekendObservedFixedHoliday(year, month, day, 1, 1)) return true;
  // Family Day (3rd Monday of Feb)
  if (month == 2 && wday == 1 && day >= 15 && day <= 21) return true;
  // Good Friday (Friday before Easter Sunday)
  int em = 0, ed = 0;
  computeEasterSunday(year, em, ed);
  struct tm easterTm = {};
  easterTm.tm_year = year - 1900;
  easterTm.tm_mon = em - 1;
  easterTm.tm_mday = ed - 2;  // Good Friday
  mktime(&easterTm);
  if ((easterTm.tm_mon + 1) == month && easterTm.tm_mday == day) return true;

  // Victoria Day (Monday preceding May 25)
  if (month == 5 && wday == 1 && day >= 18 && day <= 24) return true;
  // Canada Day (July 1)
  if (isWeekendObservedFixedHoliday(year, month, day, 7, 1)) return true;
  // Civic Holiday (1st Monday of Aug)
  if (month == 8 && wday == 1 && day >= 1 && day <= 7) return true;
  // Labour Day (1st Monday of Sep)
  if (month == 9 && wday == 1 && day >= 1 && day <= 7) return true;
  // Thanksgiving (2nd Monday of Oct)
  if (month == 10 && wday == 1 && day >= 8 && day <= 14) return true;
  // Christmas Day (Dec 25) & Boxing Day (Dec 26)
  if (month == 12 && (day == 25 || day == 26)) return true;
  int wXmas = dayOfWeek(year, 12, 25);
  if (wXmas == 5 && month == 12 && day == 28) return true;  // Sat/Sun observed
  if (wXmas == 6 && month == 12 && (day == 27 || day == 28)) return true;
  if (wXmas == 0 && month == 12 && day == 27) return true;

  return false;
}

TouPeriod schedulerGetOntarioTouPeriod(const struct tm& localTime) {
  int year = localTime.tm_year + 1900;
  int month = localTime.tm_mon + 1;
  int day = localTime.tm_mday;
  int wday = localTime.tm_wday;  // 0=Sun..6=Sat
  int hour = localTime.tm_hour;

  if (wday == 0 || wday == 6 || schedulerIsOntarioHoliday(year, month, day, wday)) {
    return TouPeriod::OFF_PEAK;
  }

  if (hour >= 19 || hour < 7) {
    return TouPeriod::OFF_PEAK;
  }

  bool isSummer = (month >= 5 && month <= 10);
  if (isSummer) {
    // Summer (May 1 - Oct 31): On-Peak 11-17, Mid-Peak 7-11 & 17-19
    return (hour >= 11 && hour < 17) ? TouPeriod::ON_PEAK : TouPeriod::MID_PEAK;
  } else {
    // Winter (Nov 1 - Apr 30): On-Peak 7-11 & 17-19, Mid-Peak 11-17
    return (hour >= 11 && hour < 17) ? TouPeriod::MID_PEAK : TouPeriod::ON_PEAK;
  }
}

bool schedulerIsOffPeak(const struct tm& localTime, const AppConfig& cfg) {
  if (cfg.ecoWeekendsOffPeak && (localTime.tm_wday == 0 || localTime.tm_wday == 6)) {
    return true;
  }
  int nowMin = localTime.tm_hour * 60 + localTime.tm_min;
  int startMin = cfg.ecoStartHour * 60 + cfg.ecoStartMin;
  int endMin = cfg.ecoEndHour * 60 + cfg.ecoEndMin;

  if (startMin == endMin) return true;
  if (startMin < endMin) {
    return nowMin >= startMin && nowMin < endMin;
  }
  // Overnight wrap-around (e.g. 19:00 -> 07:00)
  return nowMin >= startMin || nowMin < endMin;
}

void schedulerInit() {
  uint32_t nowMs = millis();
  s_pollP1 = {nowMs, 0, false};
  s_pollP2 = {nowMs, 0, false};
  s_pollP3 = {nowMs, 0, false};
}

void schedulerUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state) {
  state.effectiveTargetTemp = cfg.targetTemp;
  state.ecoActiveNow = false;
  state.touPeriod = TouPeriod::UNKNOWN;
  state.demand.autoFilterPump1 = false;

  // Periodic purge: Pump 1 LOW 30s every 30m idle; Pump 2 & Pump 3 15s every 60m idle (staggered)
  state.demand.autoPollPump1 = updatePumpPoll(
    nowMs, (state.relayPump1Lo || state.relayPump1Hi),
    PUMP_POLL_INTERVAL_MS, PUMP_POLL_DURATION_MS, false, s_pollP1,
    "Periodic temp-sampling purge: Pump 1 LOW for 30s");

  state.demand.autoPollPump2 = updatePumpPoll(
    nowMs, state.relayPump2,
    PUMP23_POLL_INTERVAL_MS, PUMP23_POLL_DURATION_MS, s_pollP3.active, s_pollP2,
    "Periodic line purge: Pump 2 ON for 15s");

  state.demand.autoPollPump3 = updatePumpPoll(
    nowMs, state.relayPump3,
    PUMP23_POLL_INTERVAL_MS, PUMP23_POLL_DURATION_MS, s_pollP2.active, s_pollP3,
    "Periodic line purge: Pump 3 ON for 15s");

  time_t now = time(nullptr);
  struct tm localTime = {};
  if (!localtime_r(&now, &localTime) || localTime.tm_year < 120) {
    return;
  }

  // Evaluate Eco Mode
  if (cfg.ecoProfile == EcoProfile::ONTARIO_TOU) {
    state.touPeriod = schedulerGetOntarioTouPeriod(localTime);
    if (cfg.ecoEnabled) {
      bool isCheap = (state.touPeriod == TouPeriod::OFF_PEAK) ||
                     (cfg.ecoHeatOnMidPeak && state.touPeriod == TouPeriod::MID_PEAK);
      if (!isCheap) {
        state.ecoActiveNow = true;
        state.effectiveTargetTemp = cfg.ecoTargetTemp;
      }
    }
  } else if (cfg.ecoEnabled) {
    bool isCheap = schedulerIsOffPeak(localTime, cfg);
    state.touPeriod = isCheap ? TouPeriod::OFF_PEAK : TouPeriod::ON_PEAK;
    if (!isCheap) {
      state.ecoActiveNow = true;
      state.effectiveTargetTemp = cfg.ecoTargetTemp;
    }
  }

  // Evaluate daily filter cycles
  int nowMinOfDay = localTime.tm_hour * 60 + localTime.tm_min;
  for (size_t i = 0; i < 2; i++) {
    const FilterWindow& fw = cfg.filterCycles[i];
    if (!fw.enabled) continue;
    int startMin = fw.startHour * 60 + fw.startMinute;
    int endMin = startMin + fw.durationMin;
    if (endMin <= 1440) {
      if (nowMinOfDay >= startMin && nowMinOfDay < endMin) {
        state.demand.autoFilterPump1 = true;
      }
    } else {
      int wrappedEnd = endMin - 1440;
      if (nowMinOfDay >= startMin || nowMinOfDay < wrappedEnd) {
        state.demand.autoFilterPump1 = true;
      }
    }
  }
}

const char* schedulerTouToString(TouPeriod p) {
  switch (p) {
    case TouPeriod::OFF_PEAK: return "OFF_PEAK";
    case TouPeriod::MID_PEAK: return "MID_PEAK";
    case TouPeriod::ON_PEAK:  return "ON_PEAK";
    default:                  return "UNKNOWN";
  }
}
