# Hot Tub Main Controller — Complete Module & Function Reference

> **Purpose:** Complete inventory of all planned modules, data types, and functions for the fresh `main_controller/` firmware rewrite, mapped against the legacy functions from `Original_code/HotTubESP32_wifi/HotTubESP32_wifi.ino` and the features recovered from live firmware `HTC_202505262130`.
>
> **Status:** Draft for Review & Sign-Off before writing source code.

---

## 1. Planned Directory & Module Map

```text
main_controller/
├── main_controller.ino      # Minimal entry point (setup/loop orchestration + WDT)
├── config.h                 # Compile-time constants, version tag, safety thresholds
├── pins.h                   # GPIO definitions & relay polarity macro
├── types.h                  # Shared enums & structs (SystemState, FaultMask, Config)
├── logger.h / .cpp          # Circular ring-buffer logger + Serial/Serial2/WS fan-out
├── storage.h / .cpp         # Persistent config load/save (LittleFS JSON or NVS)
├── sensors.h / .cpp         # Calibrated NTC ADC reading, filtering, fault & sim mode
├── buzzer.h / .cpp          # Non-blocking piezo tone/melody queue
├── relays.h / .cpp          # Relay HAL, demand arbitration, Pump 1 dead-time FSM
├── safety.h / .cpp          # Overheat, hi-limit, sensor fault, delta, freeze protection
├── heater_fsm.h / .cpp      # Heater state machine (IDLE/PRE_PURGE/HEATING/COOLDOWN/LOCKOUT)
├── scheduler.h / .cpp       # Optional NTP-driven daily filter cycle scheduler
├── network.h / .cpp         # Non-blocking WiFi STA/AP, captive DNS, mDNS, NTP + TZ
├── protocol.h / .cpp        # Unified CLI parser (USB + UART2) & [STATUS] JSON serializer
├── espnow_bridge.h / .cpp   # ESP-NOW peer management, compact telemetry & remote commands
├── web_server.h / .cpp      # ESPAsyncWebServer UI, REST API, WebSocket, web OTA upload
└── ota.h / .cpp             # ArduinoOTA + remote HTTP pull OTA with safe shutdown hook
```

---

## 2. Core Data Types (`types.h`)

| Type | Kind | Fields / Values |
| :--- | :--- | :--- |
| `Pump1Speed` | `enum class` | `OFF`, `LOW_SPEED`, `HIGH_SPEED` |
| `Pump1Transition` | `enum class` | `STEADY`, `DEADTIME_TO_LOW`, `DEADTIME_TO_HIGH` |
| `HeaterState` | `enum class` | `IDLE`, `DISABLED`, `PRE_PURGE`, `HEATING`, `COOLDOWN`, `FAULT_LOCKOUT` |
| `WifiState` | `enum class` | `DISCONNECTED`, `CONNECTING_STA`, `CONNECTED_STA`, `AP_CAPTIVE_PORTAL` |
| `LogLevel` | `enum class` | `DEBUG`, `INFO`, `WARN`, `ERROR`, `EMERGENCY`, `UPDATE` |
| `FaultFlags` | `uint16_t` bitmask | `NONE (0)`, `SENSOR1_FAULT`, `SENSOR2_FAULT`, `WATER_OVERHEAT`, `OUTLET_HILIMIT`, `LOW_FLOW_DELTA`, `RELAY_INTERLOCK` |
| `FilterWindow` | `struct` | `bool enabled`, `uint8_t startHour`, `uint8_t startMinute`, `uint16_t durationMin` |
| `EcoProfile` | `enum class` | `CUSTOM`, `ONTARIO_TOU` |
| `TouPeriod` | `enum class` | `UNKNOWN`, `OFF_PEAK`, `MID_PEAK`, `ON_PEAK` |
| `AppConfig` | `struct` | `ssid`, `password`, `targetTemp`, `heatOnOffset`, `heatOffOffset`, `ecoEnabled`, `ecoProfile`, `ecoHeatOnMidPeak`, `ecoTargetTemp`, `ecoStartHour`, `ecoStartMin`, `ecoEndHour`, `ecoEndMin`, `ecoWeekendsOffPeak`, `sensor1Offset`, `sensor2Offset`, `heaterDisabled`, `timezone`, `otaBaseUrl`, `latchedFaults`, `FilterWindow filterCycles[2]`, `uint16_t manualPumpTimeoutMin`, `uint16_t manualLightTimeoutMin`, `uint8_t espnowPeers[MAX_ESPNOW_PEERS][6]`, `uint8_t espnowPeerCount` |
| `SensorData` | `struct` | `rawMv1`, `rawMv2`, `instTemp1`, `instTemp2`, `avgTemp1`, `avgTemp2`, `delta`, `sensor1Valid`, `sensor2Valid`, `simEnabled`, `simTemp1`, `simTemp2` |
| `RelayDemand` | `struct` | Separate demand flags: `manualPump1`, `autoHeaterPump1`, `autoFreezePump1`, `autoOverheatPump1`, `autoFilterPump1`, `manualPump2`, `autoFreezePump2`, `manualPump3`, `autoFreezePump3`, `manualLight`, `overheatLightBlink`, `heaterEnergize` |
| `EspNowMsgType` | `enum class` | `STATUS_TELEMETRY`, `COMMAND`, `COMMAND_ACK`, `PAIR_BEACON` |
| `EspNowStatusPacket` | `struct` (packed) | `magic`, `version`, `seq`, `ct`, `t2`, `tt`, `pump1`, `pump2`, `pump3`, `lights`, `heaterState`, `flags` (`heaterDisabled`/`overheat`/`freezing`), `faultMask`, `wifiChannel`, `uptimeSec` |
| `EspNowCmdPacket` | `struct` (packed) | `magic`, `version`, `seq`, `cmdCode`, `floatArg`, `boolArg` |
| `EspNowAckPacket` | `struct` (packed) | `magic`, `version`, `seq`, `resultCode`, `heaterState` |
| `SystemState` | `struct` | Aggregates `SensorData`, `RelayDemand`, active physical relay outputs, `HeaterState`, `FaultFlags`, `bool freezing`, `bool overheat`, `bool ecoActiveNow`, `TouPeriod touPeriod`, `float effectiveTargetTemp`, `WifiState`, `bool ntpSynced`, `uint8_t mac[6]`, `char macStr[18]`, `char hostname[20]`, `uint32_t uptimeMs`, `esp_reset_reason_t resetReason` |

---

## 3. Complete Function List by Module

### 3.1 Entry Point (`main_controller.ino`)
| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `setup` | `void setup()` | Initialize UART0/UART2, safety-first relay `LOW` init, watchdog (`esp_task_wdt`), logger, storage, sensors, buzzer startup chime, network, web server, OTA, initial state broadcast. |
| `loop` | `void loop()` | Non-blocking cooperative scheduler: feed WDT, poll `sensorsUpdate()`, `safetyUpdate()`, `schedulerUpdate()`, `heaterUpdate()`, `relaysUpdate()`, `buzzerUpdate()`, `networkUpdate()`, `protocolUpdate()`, `espNowUpdate()`, `webServerUpdate()`, `otaUpdate()`. |

### 3.2 Logger & Ring Buffer (`logger.h / .cpp`)
*Replaces unbounded `String` log buffer from `HTC_202505262130` (fixes OOM corruption).*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `loggerInit` | `void loggerInit(size_t capacityBytes)` | Allocate fixed-size circular ring buffer (e.g. 4096 bytes) for web console history. |
| `logMessage` | `void logMessage(LogLevel level, const char* fmt, ...)` | Format prefixed log line (`[INFO]`, `[ERROR]`, `[EMERGENCY]`, `[DEBUG]`, `[UPDATE]`), write to USB `Serial`, store in ring buffer, and push to connected WebSocket clients. |
| `logRawLine` | `void logRawLine(const char* line, bool sendToSerial2)` | Emit raw structured line (e.g. `[STATUS] {...}`) to `Serial` and optionally `Serial2` without polluting/overflowing console history unnecessarily. |
| `loggerGetBuffer` | `String loggerGetBuffer()` | Return ordered snapshot of the circular log buffer for `GET /api/logs`. |
| `loggerClear` | `void loggerClear()` | Clear ring buffer (invoked by UI `Clear Log` or CLI). |

### 3.3 Persistent Storage (`storage.h / .cpp`)
*Replaces `loadConfig()` / `saveConfig()` using LittleFS + `ArduinoJson 7` (`JsonDocument`).*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `storageInit` | `bool storageInit()` | Mount LittleFS (auto-format on first boot) and verify filesystem health. |
| `storageLoadDefaults` | `void storageLoadDefaults(AppConfig& cfg)` | Populate safe factory defaults (`targetTemp = 38.0`, `timezone = "America/Toronto"`, `heaterDisabled = false`, etc.). |
| `storageLoadConfig` | `bool storageLoadConfig(AppConfig& cfg)` | Read `/config.json`, validate every field range, fall back to defaults for invalid/missing keys. |
| `storageSaveConfig` | `bool storageSaveConfig(const AppConfig& cfg)` | Write `/config.tmp` and atomically rename to `/config.json` (prevents corruption on power loss). |
| `storageFactoryReset` | `bool storageFactoryReset(AppConfig& cfg)` | Remove `/config.json`, reload defaults, and persist clean file. |

### 3.4 Temperature Sensors & Simulation (`sensors.h / .cpp`)
*Replaces `readTemperatures()` + inline calibration math; fixes `-273.15°C` / `NaN` / overwritten-average bugs.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `sensorsInit` | `void sensorsInit()` | Configure ADC resolution (12-bit) and `ADC_11db` attenuation on `PIN_TEMP_SENSOR_1` (36) and `PIN_TEMP_SENSOR_2` (39). |
| `sensorsUpdate` | `void sensorsUpdate(uint32_t nowMs, const AppConfig& cfg, SensorData& out)` | Non-blocking 500 ms sampler + 10 s rolling average accumulator (or returns simulated values if `simEnabled`). |
| `sensorsReadMillivolts` | `uint32_t sensorsReadMillivolts(uint8_t pin)` | Take 9 `analogReadMilliVolts()` samples and return median to reject electrical noise. |
| `sensorsMvToCelsius` | `bool sensorsMvToCelsius(uint32_t mv, float offset, float& tempOut)` | Validate ADC bounds (`50–3200 mV`), compute NTC resistance & Steinhart-Hart B-parameter temp, reject `NaN`/`Inf` or `< -10°C` / `> 85°C`. |
| `sensorsCalibrate` | `bool sensorsCalibrate(uint8_t sensorIndex, float measuredTempC, AppConfig& cfg)` | Compute new offset from current valid raw reading (`measured - raw`), clamp to `[-10, +10]`, reject if sensor faulted. |
| `sensorsSetSimulation` | `void sensorsSetSimulation(bool enable, float t1, float t2)` | Enable/disable bench simulation mode (RAM-only, never persisted across reboot). |

### 3.5 Non-Blocking Buzzer (`buzzer.h / .cpp`)
*Replaces blocking `beep()`, `beepDouble()`, `beepTripleSlow()`, `beepOverheatWarning()`, `startupSound()`.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `buzzerInit` | `void buzzerInit()` | Configure `PIN_SPEAKER` (GPIO 2) and clear tone queue. |
| `buzzerUpdate` | `void buzzerUpdate(uint32_t nowMs)` | Advance active note/pause sequence without `delay()`. |
| `buzzerPlayStartup` | `void buzzerPlayStartup()` | Queue 3-note ascending startup chime (`880 → 1320 → 1760 Hz`). |
| `buzzerPlayClick` | `void buzzerPlayClick()` | Queue short confirmation beep (`1000 Hz`, 80 ms). |
| `buzzerPlayWifiOk` | `void buzzerPlayWifiOk()` | Queue double beep on WiFi STA connection. |
| `buzzerPlayApMode` | `void buzzerPlayApMode()` | Queue triple slow `800 Hz` beep on SoftAP fallback. |
| `buzzerPlayAlarmPulse` | `void buzzerPlayAlarmPulse()` | Queue single `2000 Hz` overheat/fault warning pulse (respects mute flag). |
| `buzzerSetMuted` | `void buzzerSetMuted(bool muted)` | Mute/unmute alarm beeps. |

### 3.6 Relay HAL & Arbitration (`relays.h / .cpp`)
*Replaces `setupRelays()` and direct `digitalWrite()` calls scattered across `handleCommand()` and `checkHeaterLogic()`.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `relaysInit` | `void relaysInit()` | Set all 7 relay GPIOs to `OUTPUT` and immediately drive all `OFF` (fail-safe boot). |
| `relaysUpdate` | `void relaysUpdate(uint32_t nowMs, SystemState& state, const AppConfig& cfg)` | Arbitrate manual vs. automatic demands, enforce manual shutoff timers, execute Pump 1 **200 ms break-before-make dead-time** FSM, and apply hardware outputs. |
| `relaysEmergencyHeaterOff` | `void relaysEmergencyHeaterOff(SystemState& state)` | Immediately drive both `PIN_RELAY_HEATER_RED` and `PIN_RELAY_HEATER_BLACK` `OFF` synchronously (callable from safety or OTA pre-hook). |
| `relaysAllOff` | `void relaysAllOff(SystemState& state)` | Immediately de-energize all 7 relays (used before reboot/factory reset). |
| `relaysCyclePump1` | `void relaysCyclePump1(SystemState& state)` | User Pump 1 button cycle: `OFF → LOW → HIGH → OFF` when heater/safety idle; `LOW ↔ HIGH` only when heater/safety requires flow. |
| `relaysSetManualPump1` | `bool relaysSetManualPump1(Pump1Speed speed, SystemState& state)` | Explicit Pump 1 speed request (rejects `OFF` if heater is active). |
| `relaysSetManualPump2` | `void relaysSetManualPump2(bool on, SystemState& state)` | Set/toggle Pump 2 manual demand + reset manual timer. |
| `relaysSetManualPump3` | `void relaysSetManualPump3(bool on, SystemState& state)` | Set/toggle Pump 3 manual demand + reset manual timer. |
| `relaysSetManualLight` | `void relaysSetManualLight(bool on, SystemState& state)` | Update `manualLight` demand cleanly (fixes the 10 s auto-off bug). |
| `relaysGetPump1Speed` | `Pump1Speed relaysGetPump1Speed(const SystemState& state)` | Return actual physical Pump 1 state (`OFF`, `LOW_SPEED`, `HIGH_SPEED`). |
| `relaysGetPump1RunMs` | `uint32_t relaysGetPump1RunMs(uint32_t nowMs)` | Return continuous milliseconds Pump 1 has been running (for heater 10 s pre-purge check). |

### 3.7 Safety Supervisor (`safety.h / .cpp`)
*Replaces ad-hoc overheat checks in `loop()` and `checkHeaterLogic()`; adds sensor-fault, hi-limit, low-flow delta, and freeze protection.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `safetyInit` | `void safetyInit(const AppConfig& cfg, SystemState& state)` | Restore any persisted critical fault latch from config on boot. |
| `safetyUpdate` | `void safetyUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state)` | Run every 500 ms: evaluate sensor validity, water overheat (`>44°C`), outlet hi-limit (`>48°C`), low-flow delta (`>6°C` during heating), freeze protection (`<=4°C` / clear `>=8°C`), overheat light blink + alarm cadence. |
| `safetyHasCriticalFault` | `bool safetyHasCriticalFault(const SystemState& state)` | Return `true` if any heater-blocking fault bit is active or latched. |
| `safetyTriggerFault` | `void safetyTriggerFault(uint16_t faultBit, SystemState& state, AppConfig& cfg)` | Immediately call `relaysEmergencyHeaterOff()`, latch fault bit, persist if critical, log `[EMERGENCY]`. |
| `safetyClearFaults` | `bool safetyClearFaults(SystemState& state, AppConfig& cfg)` | Re-check live conditions; clear latched faults and save config **only** if all fault conditions have returned to safe bounds. |
| `safetyFaultToString` | `String safetyFaultToString(uint16_t faultMask)` | Format active fault bitmask as human-readable string (e.g. `"NONE"`, `"OVERHEAT"`, `"SENSOR2_FAULT|LOW_FLOW"`). |

### 3.8 Heater State Machine (`heater_fsm.h / .cpp`)
*Replaces `checkHeaterLogic()` and fixes cooldown/overheat/averaging conflicts.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `heaterInit` | `void heaterInit(SystemState& state)` | Initialize FSM to `IDLE` (or `DISABLED` / `FAULT_LOCKOUT` per config). |
| `heaterUpdate` | `void heaterUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state)` | Execute deterministic state transitions (`IDLE` ↔ `PRE_PURGE` ↔ `HEATING` ↔ `COOLDOWN`, `DISABLED`, `FAULT_LOCKOUT`) using `state.effectiveTargetTemp`, configurable `heatOnOffset`/`heatOffOffset` envelope, 10 s pre-purge, and 30 s cooldown. |
| `heaterSetDisabled` | `void heaterSetDisabled(bool disabled, AppConfig& cfg, SystemState& state)` | Enable/disable heater cleanly (transitions `HEATING → COOLDOWN` if currently active) and persist. |
| `heaterStateToString` | `const char* heaterStateToString(HeaterState s)` | Return string label (`"IDLE"`, `"PRE_PURGE"`, `"HEATING"`, `"COOLDOWN"`, `"DISABLED"`, `"LOCKOUT"`). |

### 3.9 Economy & Filter Cycle Scheduler (`scheduler.h / .cpp`)
*New modular capability enabled by NTP time sync + POSIX DST.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `schedulerInit` | `void schedulerInit()` | Initialize scheduler state. |
| `schedulerUpdate` | `void schedulerUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state)` | Evaluate Eco Mode (`ONTARIO_TOU` or `CUSTOM`) to compute `state.touPeriod`, `state.ecoActiveNow`, and `state.effectiveTargetTemp` (safely falling back to `cfg.targetTemp` if NTP unsynced), and assert/release `autoFilterPump1` demand for daily `filterCycles[]`. |
| `schedulerGetOntarioTouPeriod` | `TouPeriod schedulerGetOntarioTouPeriod(const struct tm& localTime)` | Compute Alectra/OEB Winter (Nov–Apr) & Summer (May–Oct) `OFF_PEAK` / `MID_PEAK` / `ON_PEAK` period, including weekends and the 10 Ontario statutory holidays. |
| `schedulerIsOntarioHoliday` | `bool schedulerIsOntarioHoliday(int year, int month, int day, int wday)` | Calculate fixed and movable Ontario statutory holidays (including Easter/Good Friday). |
| `schedulerIsOffPeak` | `bool schedulerIsOffPeak(const struct tm& localTime, const AppConfig& cfg)` | Check if current local time is off-peak under `CUSTOM` window mode (handles overnight wrap-around & weekend override). |

### 3.10 Network, Captive Portal & NTP (`network.h / .cpp`)
*Replaces blocking `setupWiFi()` and adds non-blocking reconnect + NTP/POSIX TZ management.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `networkInit` | `void networkInit(const AppConfig& cfg, SystemState& state)` | Initialize WiFi adapter (`WIFI_STA`), extract 6-byte MAC via `WiFi.macAddress()`, populate `state.mac`, `state.macStr` (`XX:XX:XX:XX:XX:XX`), and `state.hostname` (`HotTub_<MAC4>`), log `[DEBUG]: MAC Address: ...`, call `WiFi.setHostname()` **before** `WiFi.begin()`, and start non-blocking STA connect (or SoftAP if SSID empty). |
| `networkUpdate` | `void networkUpdate(uint32_t nowMs, const AppConfig& cfg, SystemState& state)` | Handle STA timeout → SoftAP (`state.hostname` / `"admin1234"`) + captive `DNSServer` fallback, periodic background STA retry, mDNS init, and NTP sync detection. |
| `networkReconnect` | `void networkReconnect(const AppConfig& cfg, SystemState& state)` | Trigger immediate non-blocking STA reconnect after credential update. |
| `networkApplyTimezone` | `bool networkApplyTimezone(const char* ianaTz)` | Look up IANA timezone name (e.g. `"America/Toronto"`) in POSIX TZ table and call `configTzTime()`. |
| `networkGetIsoDateTime` | `String networkGetIsoDateTime()` | Format current local time as `"YYYY-MM-DDTHH:MM:SS"` (or `"1970-01-01T00:00:00"` if unsynced). |
| `networkGetMacString` | `const char* networkGetMacString(const SystemState& state)` | Return cached formatted MAC `"XX:XX:XX:XX:XX:XX"` (used in `[STATUS]`, logs, and diagnostics). |
| `networkGetHostname` | `const char* networkGetHostname(const SystemState& state)` | Return cached `"HotTub_<MAC4>"` string (used for DHCP hostname, SoftAP SSID, and mDNS). |
| `networkGetIpString` | `String networkGetIpString(const SystemState& state)` | Return STA IP or SoftAP IP depending on active mode. |

### 3.11 Unified Protocol & Telemetry (`protocol.h / .cpp`)
*Replaces `processCommand()`, `getValue()`, and live `[STATUS]` broadcast. `Serial` (UART0) handles USB debug/CLI; `Serial2` (UART2 GPIO 16/17) is the single dedicated wired link to the top controller.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `protocolInit` | `void protocolInit()` | Initialize non-blocking line buffers for `Serial` (USB) and `Serial2` (single wired top controller on UART2 GPIO 16/17). |
| `protocolUpdate` | `void protocolUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state)` | Poll `Serial` and `Serial2` non-blockingly for `\n`-terminated lines; broadcast `[STATUS] {...}` every 10 s and immediately whenever a relay/heater/fault/target state changes. |
| `protocolExecuteCommand` | `String protocolExecuteCommand(const String& line, AppConfig& cfg, SystemState& state)` | Parse `<command> [args...]` cleanly, dispatch to the appropriate module, log execution, and return a clean response string (shared by USB, UART2, and HTTP `/serial`). |
| `protocolBuildStatusJson` | `String protocolBuildStatusJson(const AppConfig& cfg, const SystemState& state)` | Serialize the full `[STATUS]` JSON payload using `ArduinoJson 7` (`JsonDocument`). |
| `protocolBuildUiStatusJson` | `String protocolBuildUiStatusJson(const AppConfig& cfg, const SystemState& state)` | Serialize the backwards-compatible `/status.html?action=status` & `/api/status` JSON object. |
| `protocolBroadcastStatusNow` | `void protocolBroadcastStatusNow(const AppConfig& cfg, const SystemState& state)` | Emit `[STATUS] {...}` immediately to `Serial`, `Serial2`, `espNowBroadcastStatus()`, and WebSocket clients. |

### 3.12 ESP-NOW Bridge (`espnow_bridge.h / .cpp`)
*New wireless peer-to-peer link for additional controllers (`cyd_display/`, wireless topside panels, remotes).*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `espNowInit` | `bool espNowInit(const AppConfig& cfg)` | Initialize ESP-NOW after WiFi driver init (`WIFI_STA` / `WIFI_AP_STA`), register RX/TX callbacks, and load saved peers from `cfg.espnowPeers`. |
| `espNowUpdate` | `void espNowUpdate(uint32_t nowMs, AppConfig& cfg, SystemState& state)` | Drain thread-safe RX command queue from ESP-NOW callback into main loop, send `EspNowAckPacket`, and handle periodic/channel-change status broadcasts. |
| `espNowBroadcastStatus` | `void espNowBroadcastStatus(const AppConfig& cfg, const SystemState& state)` | Pack `EspNowStatusPacket` (`< 64 bytes`) and transmit to all registered peers (or broadcast peer if enabled). |
| `espNowAddPeer` | `bool espNowAddPeer(const uint8_t mac[6], AppConfig& cfg)` | Validate MAC, register with `esp_now_add_peer()`, and persist to config. |
| `espNowRemovePeer` | `bool espNowRemovePeer(const uint8_t mac[6], AppConfig& cfg)` | Unregister peer with `esp_now_del_peer()` and remove from config. |
| `espNowOnDataRecv` | `void espNowOnDataRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len)` | ISR/WiFi-task callback: validate magic/version/length and enqueue `EspNowCmdPacket` into lock-free/mutex ring for safe main-loop execution. |
| `espNowOnDataSent` | `void espNowOnDataSent(const wifi_tx_info_t* info, esp_now_send_status_t status)` | Track delivery success/failure counts per peer for diagnostics. |

### 3.13 Web Server, REST API & WebSocket (`web_server.h / .cpp`)
*Replaces synchronous `WebServer`, `handleRoot()`, `handleSaveCfg()`, `handleCommand()`, `handleStatus()`.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `webServerInit` | `void webServerInit(AppConfig& cfg, SystemState& state)` | Configure `ESPAsyncWebServer` routes, WebSocket `/ws` handler, and captive portal redirect handler. |
| `webServerUpdate` | `void webServerUpdate(uint32_t nowMs, const AppConfig& cfg, const SystemState& state)` | Clean up dead WebSocket clients (`ws.cleanupClients()`) and push periodic/event JSON updates over `/ws`. |
| `webServerNotifyLog` | `void webServerNotifyLog(const char* line)` | Push a single log line to connected WebSocket clients for live console streaming. |
| `handleGetRoot` | *(route handler)* | Serve modern responsive Front Control Page (`GET /`): target temp stepper/slider, individual Pump 1/2/3 & Light controls, Heater & Eco toggles, live temps & alerts. |
| `handleGetSettings` | *(route handler)* | Serve Configuration Page (`GET /settings`): WiFi, ESP-NOW peers, heating envelope & calibration, Eco off-peak schedule, timezone, and filter cycles. |
| `handleGetSystem` | *(route handler)* | Serve System & OTA Page (`GET /system`): live WebSocket serial console, `.bin` upload + remote OTA, diagnostics, `simtemp`, and factory reset. |
| `handleGetStatus` | *(route handler)* | Serve JSON for `GET /status.html?action=status` and `GET /api/status`. |
| `handleGetConfig` / `handlePostConfig` | *(route handler)* | Serve/update full JSON config (`GET /api/config`, `POST /api/config`) with password masked on GET. |
| `handleLegacyRelayToggle` | *(route handler)* | Handle legacy `GET /pump1lo`, `/pump2`, `/pump3`, `/light`. |
| `handlePostControl` | *(route handler)* | Structured JSON control endpoint (`POST /api/control`). |
| `handlePostSaveCfg` | *(route handler)* | Validate and persist SSID, optional password (blank keeps current), targetTemp, timezone, and offsets (`POST /saveCfg`). |
| `handlePostSerial` | *(route handler)* | Execute CLI command via `protocolExecuteCommand()` and return its exact output (`POST /serial`). |
| `handleGetLogs` | *(route handler)* | Return circular log buffer (`GET /api/logs`) and clear via `DELETE /api/logs`. |
| `handleWebOtaUpload` | *(route handler)* | Handle `POST /update` firmware `.bin` upload via `Update.h` (calls `relaysEmergencyHeaterOff()` before starting). |

### 3.14 OTA Updates (`ota.h / .cpp`)
*Replaces inline `ArduinoOTA` setup, `convertMonth()`, and `checkupdate`/`firmwareupgrade` blocks.*

| Function | Signature | Responsibility |
| :--- | :--- | :--- |
| `otaInit` | `void otaInit(SystemState& state)` | Configure `ArduinoOTA` (`HotTubOTA`), attach `onStart` safe heater-cutoff hook, progress/error logging, and reboot handler. |
| `otaUpdate` | `void otaUpdate()` | Service `ArduinoOTA.handle()` and any queued asynchronous HTTP pull OTA task. |
| `otaCheckRemoteVersion` | `String otaCheckRemoteVersion(const AppConfig& cfg)` | Fetch `<otaBaseUrl>/htc_version.txt`, compare `HTC_YYYYMMDDHHMM` numerically against running `FIRMWARE_VERSION`, and return status message. |
| `otaStartRemoteUpgrade` | `bool otaStartRemoteUpgrade(const AppConfig& cfg, SystemState& state)` | Safely cut heater relays, download `<otaBaseUrl>/htc_firmware.bin` via `HTTPUpdate`, log progress/errors, and reboot on success. |
| `otaCompareVersions` | `int otaCompareVersions(const String& remoteVer, const String& localVer)` | Parse `HTC_YYYYMMDDHHMM` timestamps (`-1` older, `0` same, `+1` newer). |

---

## 4. Legacy-to-New Function Traceability Matrix

| Legacy Function (`Original_code` / Live `HTC_202505262130`) | New Location & Function(s) | Improvement in Rewrite |
| :--- | :--- | :--- |
| `setupRelays()` | `relaysInit()` | Configurable polarity; guaranteed `LOW` before any other init |
| `loadConfig()` / `saveConfig()` | `storageLoadConfig()` / `storageSaveConfig()` | Atomic LittleFS writes, full range validation, `ArduinoJson 7`, persists `timezone` & `faultLatched` |
| `readTemperatures()` | `sensorsUpdate()`, `sensorsReadMillivolts()`, `sensorsMvToCelsius()` | Factory-calibrated `analogReadMilliVolts()`, median filter, open/short/`NaN` fault detection, preserves 10 s rolling average |
| `checkHeaterLogic()` + `loop()` overheat check | `safetyUpdate()` + `heaterUpdate()` | Clean separation of safety vs. thermostat FSM; adds Sensor 2 hi-limit, low-flow delta, freeze protection, unified thresholds |
| `handleCommand()` | `relaysCyclePump1()`, `relaysSetManual*()` | Adds 200 ms Pump 1 break-before-make dead-time; fixes `manualLight` overwrite bug & cooldown override bug |
| `beep*()` / `startupSound()` | `buzzerPlay*()` + `buzzerUpdate()` | 100% non-blocking tone queue (zero `delay()`) |
| `toggleLightsDuringOverheat()` | `safetyUpdate()` + `relaysUpdate()` | Non-blocking timer without `Ticker` ISR/race hazards; cleanly restores user light state |
| `setupWiFi()` | `networkInit()` + `networkUpdate()` | Non-blocking STA connect, SoftAP captive portal, periodic STA retry, NTP + POSIX DST TZ |
| `setupWebServer()`, `handleRoot()`, `handleSaveCfg()`, `handleStatus()` | `webServerInit()`, `handleGet*()`, `handlePost*()`, `/ws` | Async server, fixed `saveCfg()` JS, no `setInterval` leak, password never echoed, WebSocket live updates, Web `.bin` upload |
| `processCommand()` + `getValue()` | `protocolExecuteCommand()` | Unified parser for USB, UART2, and Web; clean argument parsing; adds `help`, `status`, `getconfig`, `pump1/2/3`, `settimezone`, `clearfault`, `simtemp`, `factoryreset` |
| Live `[STATUS]` broadcast | `protocolBuildStatusJson()` + `protocolBroadcastStatusNow()` | Backwards-compatible 22 keys + new `heaterState`, `fault`, `t2`, `pump1`; ring-buffered logging fixes OOM leak |
| `convertMonth()` + `checkupdate` / `firmwareupgrade` | `otaCheckRemoteVersion()`, `otaStartRemoteUpgrade()`, `otaCompareVersions()` | Clean `HTC_YYYYMMDDHHMM` comparison; safe pre-OTA heater cutoff; configurable server URL |
| Stubs: `syncWithTouchPanel()`, `sendStatusToPanel()` | `protocolUpdate()` over `Serial2` (GPIO 16/17) + `espnow_bridge` | Single wired UART2 (`Serial2`) JSON/CLI bridge for the top controller + ESP-NOW wireless bridge for additional controllers (`cyd_display/`, wireless panels) |
