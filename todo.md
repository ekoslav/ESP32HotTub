# Hot Tub Main Controller — Fresh Firmware Rebuild Plan (`todo.md`)

> **Goal:** Rebuild the Balboa EL2000 replacement ESP32 main controller firmware cleanly from scratch in `main_controller/`, preserving all working functionality recovered from the April 2025 source code and the live May 2025 ESP32, while fixing critical safety bugs and designing clean interfaces for `cyd_display/` and `switch_top_controller/`.
>
> **Specifications:** See `./documents/README.md`, `./documents/application_description.md`, and `./documents/function_reference.md` for the full behavioral spec and module/function inventory.

---

## 1. Extracted Current Functionality (Baseline Reference)

### Sources Audited
1. **Saved source code (Apr 27, 2025):** `main_controller/Original_code/HotTubESP32_wifi/HotTubESP32_wifi.ino` (version `Apr 27 2025 12:40`)
2. **Reference ESP32 on Bench (DO NOT FLASH — Keep Intact):**
   - Connected to a spare Balboa EL2000 power/relay board with replaced logic controller (bench setup — disconnected Sensor 2 reading `-273.15°C` is expected on this bench unit).
   - USB: `Bus 001 Device 042` / `/dev/ttyUSB0`, Web UI `http://192.168.6.131`
   - Chip: `ESP32-D0WD-V3 (revision v3.1)`, 40 MHz crystal, 4 MB flash, factory eFuse Vref calibration
   - MAC: `3C:8A:1F:A4:09:30`
   - Running version: **`HTC_202505262130`** (May 26, 2025 — ~1 month newer than `Original_code`)
   - **Rule:** Leave this reference ESP32 completely untouched. All new builds and flashing/testing will target a **separate fresh ESP32 board**.

### Hardware Pinout (ESP32-WROOM-32 → Balboa EL2000 Relay Board)
| Signal | GPIO | Direction | Notes / Wire Color |
| :--- | :---: | :---: | :--- |
| `RELAY_PUMP1LO` | `13` | Output (Active HIGH) | Pump 1 Low Speed (Orange) |
| `RELAY_PUMP1HI` | `12` | Output (Active HIGH) | Pump 1 High Speed (Red) — **boot strapping pin (MTDI); must stay LOW on reset** |
| `RELAY_PUMP2` | `14` | Output (Active HIGH) | Pump 2 (Green) |
| `RELAY_PUMP3` | `27` | Output (Active HIGH) | Pump 3 (Purple) |
| `RELAY_LIGHT` | `25` | Output (Active HIGH) | Tub Lights (Brown) |
| `RELAY_HEATER_RED` | `32` | Output (Active HIGH) | Heater L1 Relay (Blue) |
| `RELAY_HEATER_BLACK` | `33` | Output (Active HIGH) | Heater L2 Relay (Yellow) |
| `SPEAKER_PIN` | `2` | Output (Tone/PWM) | Piezo/Speaker+ (Speaker- to GND) — **boot strapping pin** |
| `TEMP_SENSOR_1` | `36` (VP) | Analog In (ADC1_CH0) | Input / water temperature — 10kΩ NTC (B=3950) + 10kΩ divider to 3.3V |
| `TEMP_SENSOR_2` | `39` (VN) | Analog In (ADC1_CH3) | Output / heater tube temperature — 10kΩ NTC (B=3950) + 10kΩ divider to 3.3V |
| `Serial` (UART0) | `1/3` | UART 115200 8N1 | USB debug & CLI |
| `Serial2` (UART2) | `16` (RX) / `17` (TX) | UART 115200 8N1 | External panel link (`cyd_display` / `switch_top_controller`) |

### Features Present in `Original_code` (Apr 27, 2025)
- **Relay & Pump Logic:**
  - All relays initialized `LOW` at startup.
  - Pump 1 two-speed cycling: `OFF → LOW → HIGH → OFF` when heater is OFF; `LOW ↔ HIGH` only while heater is ON (cannot turn Pump 1 off during heating).
  - Pump 2, Pump 3, and Lights toggle relays.
- **Temperature & Heater Control:**
  - 10kΩ NTC Steinhart-Hart B-parameter conversion (`R0=10000`, `B=3950`, `T0=298.15K`) with per-sensor offsets (`sensor1Offset`, `sensor2Offset`).
  - Target temperature range `10.0°C – 41.0°C` (default `39.0°C` in original code, `32.0°C` on live unit).
  - Hysteresis: heat ON below `targetTemp - 1.0°C`, heat OFF at `targetTemp - 0.5°C`.
  - **10 s Pump 1 Low pre-run** before energizing dual heater relays (`RELAY_HEATER_RED` + `RELAY_HEATER_BLACK`).
  - **30 s Pump 1 post-heat cooldown** after heater turns OFF.
  - Overheat emergency response (`>45°C` instant / `>46°C` averaged): cut heater relays, set `heaterDisabled = true`, force Pump 1 LOW on, blink tub lights every 2 s + beep.
- **Audio Feedback:** Startup chime, button beep, WiFi connected double-beep, AP mode triple-slow beep, overheat warning tone.
- **Networking & Storage:**
  - WiFi STA connect (30 s timeout), hostname `HotTub_<MAC4>`.
  - Fallback SoftAP (`HotTub_<MAC4>` / `admin1234`) + wildcard `DNSServer` captive portal.
  - Persistent config in SPIFFS `/config.json` (`ssid`, `password`, `targetTemp`, `sensor1Offset`, `sensor2Offset`, `heaterDisabled`).
- **Web Interface & HTTP Endpoints (Port 80):**
  - `GET /` — Dashboard HTML with live polling every 10 s.
  - `GET /status.html?action=status` — JSON telemetry for UI.
  - `GET /pump1lo`, `/pump2`, `/pump3`, `/light` — Relay controls.
  - `POST /saveCfg` — Update WiFi/target temp config.
  - `POST /serial` — Execute CLI commands remotely via JSON `{"command": "..."}`.
- **CLI Command Processor (shared across USB `Serial`, `Serial2`, and HTTP `/serial`):**
  - `reboot`, `setwifiname <ssid>`, `setwifipassword <pwd>`, `connectwifi`
  - `calibratesensor1 <temp>`, `calibratesensor2 <temp>`
  - `settargettemperature <temp>`, `disableheater <on|off>`, `lights <on|off>`
  - `checkupdate`, `firmwareupgrade`
- **OTA Updates:**
  - `ArduinoOTA` (`HotTubOTA` via mDNS) + HTTP pull OTA.

### Additional Features Recovered ONLY from the Live ESP32 (`HTC_202505262130`, May 26, 2025)
- **Version Format:** Standardized to `HTC_YYYYMMDDHHMM` (e.g. `HTC_202505262130`).
- **NTP Time Sync & Timezone Support:**
  - Syncs GMT time via NTP on boot (`[INFO]: Waiting for NTP time sync` → `[INFO]: GMT Time synced: ...`).
  - Web UI dropdown with 14 Canadian timezones + `UTC` (default `America/Toronto`).
- **Freeze Protection Flag (`freezing`):**
  - Added `"freezing": false` to both `/status.html?action=status` and `[STATUS]` JSON output.
- **Periodic `[STATUS]` JSON Telemetry Broadcast (every 10 s + on state change):**
  - Emits 22-field JSON payload for external display/controllers:
    ```json
    {"datetime":"2026-12-07T22:35:27","heater":true,"heaterDisabled":false,"overheat":false,"freezing":false,"lights":false,"ct":25.79,"tt":32,"wifimode":"ST","ssid":"defaultSSID","ip":"192.168.6.131","sensordelta":298.94,"timestamp":20010,"relay_pump1_lo":1,"relay_pump1_hi":0,"relay_pump2":0,"relay_pump3":0,"relay_light":0,"relay_heater_red":1,"relay_heater_black":1,"version":"HTC_202505262130","timezone":"America/Toronto","MAC":"3C:8A:1F:A4:09:30"}
    ```
- **Web Serial Console UI:**
  - Added `<textarea id="serialResponse">` + `Clear Log` button with color-coded prefixes (`[ERROR]`, `[EMERGENCY]`, `[DEBUG]`, `[UPDATE]`).
  - `/serial` returns buffered log output; unrecognized commands log `[Info]: Command not recognized: <cmd>`.
- **Self-Hosted HTTP OTA Server:**
  - Moved from GitHub Releases to `http://hottub.automation.itwizard.ca/firmware/hottub/htc_version.txt` (currently returning HTTP 502).

---

## 2. Known Bugs & Safety Hazards to Eliminate in the Rewrite

> **High Priority:** These issues exist in the April/May 2025 firmware and MUST be fixed by design in the fresh build.

1. **CRITICAL — No Sensor Fault / Dry-Fire Protection:** When Sensor 2 is open/disconnected (e.g. reading `-273.15°C` on the bench), the heater relays **still energize**. In production on a real tub, an open/shorted thermistor (`ADC = 0` or `4095`) causes `log(0)`/`NaN`/div-by-zero and can lock the heater ON or blind overheat detection. (For bench testing without physical thermistors, add an explicit opt-in mock/simulation mode rather than disabling safety by default.)
2. **CRITICAL — Outlet Sensor (`TEMP_SENSOR_2`) & Delta Never Checked:** Sensor 2 (heater outlet hi-limit) and `|temp2 - temp1|` (low-flow / stuck relay detection) are displayed but ignored by heater safety logic.
3. **CRITICAL — Zero Dead-Time Between Pump 1 Low & High Relays:** Switching `RELAY_PUMP1LO` and `RELAY_PUMP1HI` back-to-back risks energizing both AC motor windings simultaneously while mechanical relay contacts open (~5–15 ms). Needs a **150–250 ms break-before-make delay**.
4. **CRITICAL — 10-Second Temperature Averaging Is Overwritten:** `loop()` averages samples for 10 s, then `checkHeaterLogic()` immediately overwrites `currentTemp`/`sensor2Temp` with a single fresh `readTemperatures()` call.
5. **CRITICAL — Inconsistent Overheat Thresholds & Non-Persistent Latch:** `loop()` checks `> 45.0°C` while `checkHeaterLogic()` checks `> 46.0°C` (flapping between 45–46°C), and `heaterDisabled` is not persisted across power cycles during an overheat fault.
6. **BUG — Lights Auto-Turn Off Every 10 s:** `handleCommand("light")` toggles `RELAY_LIGHT` without updating `lightRequested`, so `checkHeaterLogic()` resets the relay back to `lightRequested` (`LOW`) every 10 s.
7. **BUG — Cooldown Kills Manually Activated Pump 1:** The 30 s post-heat cooldown unconditionally turns Pump 1 OFF even if the user manually switched Pump 1 to HIGH/LOW.
8. **BUG — Unbounded Serial Log Buffer (Memory Leak / OOM):** Confirmed live — accumulating `[STATUS]` every 10 s exhausts heap within ~20 minutes and corrupts the log output into `[STATUS] [STATUS] ...`.
9. **BUG — Broken Web UI JavaScript in Live Build:** `saveCfg()` on `192.168.6.131` is truncated (missing `fetch()` and `parsedTemp`); `updateStatus()` creates a new `setInterval(..., 1000)` every 10 s (timer leak); HTML exposes WiFi password in plaintext; malformed `<tr>`/`<span>` tags; UI guesses heater status instead of reading `data.heaterStatus`.
10. **BUG — Blocking Calls & No Watchdog:** Blocking `delay()` in buzzer tones, 30 s WiFi wait, NTP sync, and HTTP OTA starve safety checks. No ESP32 Task Watchdog (`esp_task_wdt`).
11. **DEV/HARDWARE NOTE — Unstable USB-UART Bridge & Toolchain:** `/dev/ttyUSB0` (CP2102) showed intermittent dropped/`0xFF` bytes and `TIOCMSET` `Errno 75` during `esptool`. Use a direct USB port/short cable for initial flashing, then LAN OTA. Installed Arduino environment already has `esp32:esp32 3.3.10`, `ArduinoJson 7.4.3`, `ESP Async WebServer 3.12.1`, and `Async TCP 3.6.1` (migrate from deprecated `DynamicJsonDocument` to `JsonDocument`).

---

## 3. Fresh Build Roadmap (`todo.md` Checklist)

### Phase 0 — Architecture, Project Setup & Toolchain
- [x] Decide build system for `main_controller/` (`arduino-cli` sketch compatible with `esp32:esp32 3.3.10` and `ArduinoJson 7.4.3`)
- [x] Design modular file structure under `main_controller/`:
  - `config.h` / `pins.h` / `types.h` — Pinout, hardware limits, enums/structs, version constant (`HTC_YYYYMMDDHHMM`)
  - `logger.h/.cpp` — Fixed 4 KB circular ring-buffer logger + `Serial` / `Serial2` / WebSocket hook
  - `storage.h/.cpp` — LittleFS `/config.json` with atomic temp-file write & schema validation
  - `sensors.h/.cpp` — Calibrated ADC reading (`analogReadMilliVolts()`), NTC math, filtering, fault detection
  - `relays.h/.cpp` — Relay abstraction, Pump 1 break-before-make state machine, manual vs. auto ownership
  - `buzzer.h/.cpp` — Non-blocking tone/melody queue
  - *(Next phases: `safety`, `heater_fsm`, `scheduler`, `network`, `protocol`, `espnow_bridge`, `web_server`, `ota`)*
- [ ] Set up Git repository and `.gitignore` (never commit WiFi credentials or build binaries)
- [x] **Board assignment:** `3C:8A:1F:A4:16:C8` (`192.168.6.132`, `HotTub_16C8`) moved to live environment for secondary testing; `3C:8A:1F:A4:09:30` (`192.168.6.131`, `HotTub_0930`) released for bench testing
- [x] Populate `./web_flasher/firmware/main_controller/` (`bootloader.bin`, `partitions.bin`, `boot_app0.bin`, `firmware.bin`) and update `./web_flasher/manifests/main_controller.json` version on each release build (same layout for `switch_top_controller/` and `cyd_display/`) so initial Chrome WebSerial flashing works from any HTTPS subfolder
- [x] Flash the fresh ESP32 **once via USB at the computer** (or via `./web_flasher` in Chrome) with WiFi + Web/OTA enabled, then move it to the remote EL2000 bench for **100% WiFi-based flashing, logging, and testing**
- [x] Add opt-in **Bench Simulation Mode** (`simtemp <t1> <t2>` / `simfault <sensor1|sensor2|off>`) controllable over CLI/WiFi so all heater, overheat, hi-limit, delta, sensor-fault, and freeze states can be tested remotely without physical wiring changes

### Phase 1 — Core Hardware Abstraction & Safety Foundation (No WiFi Yet)
- [x] Implement `pins.h` matching the verified Balboa EL2000 GPIO map; verify all relays boot `LOW`
- [x] Implement ESP32 Task Watchdog Timer (`esp_task_wdt`) and ensure `loop()` is 100% non-blocking (zero `delay()` in control/audio paths)
- [x] Implement `sensors`:
  - [x] Use `analogReadMilliVolts()` with 12-bit attenuation (`ADC_11db`) to leverage ESP32-D0WD-V3 factory eFuse calibration
  - [x] Multi-sample median/EMA filtering for both `TEMP_SENSOR_1` (inlet) and `TEMP_SENSOR_2` (outlet)
  - [x] Detect sensor faults: open circuit (`< 50 mV`), short circuit (`> 3200 mV`), `NaN`/`Inf`, or out-of-range (`< -10°C` or `> 85°C`)
  - [x] Support 1-point offset calibration (`calibratesensor1`, `calibratesensor2`) persisted to storage
- [x] Implement `relays`:
  - [x] Enforce Pump 1 mutual exclusion with **200 ms break-before-make dead-time** between `RELAY_PUMP1LO` and `RELAY_PUMP1HI`
  - [x] Track separate **manual pump/light requests** vs. **automatic requests** (heater/freeze/filter) so heater cooldown never kills a manually requested pump and lights never get overwritten
  - [x] Enforce interlock: Pump 1 cannot be turned OFF while heater relays are energized
  - [x] Add optional auto-shutoff safety timers for manual pumps/lights (e.g., 20–30 min jets, 60 min light — configurable)
- [x] Implement non-blocking `buzzer` state machine (startup chime, click beep, WiFi OK, AP fallback, overheat alarm)

### Phase 2 — Deterministic Heater & Safety State Machine
- [x] Implement `heater_fsm` with explicit states:
  - `OFF` / `IDLE`
  - `PRE_PURGE` (Pump 1 LOW on for 10 s before energizing heater)
  - `HEATING` (both `RELAY_HEATER_RED` and `RELAY_HEATER_BLACK` ON; hysteresis e.g. ON `< target - 0.5°C` or `-1.0°C`, OFF `>= target`)
  - `COOLDOWN` (heater OFF, Pump 1 stays running for 30 s unless manual demand keeps it on)
  - `DISABLED` (user disabled via `disableheater on`)
  - `FAULT_LOCKOUT` (latched safety fault; requires explicit `clearfault` / reset after condition clears)
- [x] Implement all safety interlocks in `safety`:
  - [x] **Sensor Fault Lockout:** Immediately cut heater if Sensor 1 OR Sensor 2 is disconnected/shorted/invalid (bench simulation mode available via explicit `simtemp`/`simfault`)
  - [x] **Water Overheat (`TEMP_SENSOR_1 > 44.0°C`):** Instant heater cut, force Pump 1 LOW, latch lockout, blink light + alarm beep
  - [x] **Heater Outlet Hi-Limit (`TEMP_SENSOR_2 > 48.0°C`):** Instant heater cut + lockout
  - [x] **Low-Flow / Dry-Fire Delta Check (`TEMP_SENSOR_2 - TEMP_SENSOR_1 > 6.0°C` while heating for >5 s):** Cut heater + lockout (detects airlock/clogged filter/failed pump!)
  - [x] **Freeze Protection (`freezing` state):**
    - Trigger when `TEMP_SENSOR_1 <= 4.0°C`
    - Force Pump 1 LOW
    - Enable emergency heating (if heater not faulted) until temperature recovers above `8.0°C`
    - Expose `"freezing": true/false` in all status payloads
- [x] Implement configurable heating envelope (`heatOnOffset`, `heatOffOffset`, min/max bounds) and **Economy ("Eco") Mode** time-of-use scheduler:
  - [x] Built-in **Alectra / Ontario OEB TOU** profile (Winter Nov–Apr & Summer May–Oct On/Mid/Off-Peak + weekends + 10 Ontario statutory holidays computed from NTP time)
  - [x] Custom off-peak window fallback + safe fallback if NTP unsynced (freeze protection always overrides Eco)
- [x] Add **Scheduled Filter Cycles** (2× daily circulation using NTP clock, configurable start/duration)

### Phase 3 — Persistent Config, Networking & Time
- [x] Migrate persistent storage to **LittleFS** with atomic write + defaults fallback:
  - `ssid`, `password`, `targetTemp` (`10.0 – 41.0°C`), `sensor1Offset`, `sensor2Offset`, `heaterDisabled`, `timezone`, `otaUrl`, `filterSchedule`, `eco*`, `espnowPeers`
- [x] Implement non-blocking WiFi manager:
  - [x] Connect STA using stored credentials; hostname `HotTub_<MAC4>` (set **before** `WiFi.begin()`)
  - [x] Fall back to SoftAP (`HotTub_<MAC4>` / `admin1234`) + captive portal DNS if STA fails or SSID empty
  - [x] Periodically retry STA in background without blocking heater/safety loops!
- [x] Implement NTP sync + POSIX TZ string mapping (14 Canadian timezones + `UTC` with automatic DST via `configTzTime()`)
- [x] Start mDNS (`HotTub_<MAC4>.local`)

### Phase 4 — Unified Telemetry, Single-UART2 Top Controller & ESP-NOW Bridge
- [x] Reserve `UART0` (`Serial`) strictly for USB debug/CLI and dedicate `UART2` (`Serial2`, GPIO 16/17) as the single wired link to `switch_top_controller/`:
  - [x] Keep backwards-compatible `[STATUS] {...}` JSON telemetry every 10 s + immediately on any state change
  - [x] Include all 22 live fields (`datetime`, `heater`, `heaterDisabled`, `overheat`, `freezing`, `lights`, `ct`, `tt`, `wifimode`, `ssid`, `ip`, `sensordelta`, `timestamp`, `relay_*`, `version`, `timezone`, `MAC`) plus new `t2`, `fault`, `heaterState`, `pump1`, `ecoEnabled`, `ecoActive`, `touPeriod`, `channel` fields
  - [x] Implement fixed-size circular log ring buffer (4 KB) — **never unbounded `String` growth**
- [x] Implement full CLI command set with clean structured responses:
  - [x] Existing commands: `reboot`, `setwifiname`, `setwifipassword`, `connectwifi`, `calibratesensor1`, `calibratesensor2`, `settargettemperature`, `disableheater`, `lights`, `checkupdate`, `firmwareupgrade`
  - [x] New useful commands: `help`, `status`, `getconfig`, `settimezone <tz>`, `pump1 <off|low|high|cycle>`, `pump2 <on|off|toggle>`, `pump3 <on|off|toggle>`, `ecomode <on|off>`, `clearfault`, `espnowadd`, `espnowdel`, `espnowlist`, `simtemp`, `simfault`, `factoryreset`
- [x] Implement **ESP-NOW Bridge (`espnow_bridge`)** for additional wireless controllers (`cyd_display/`, auxiliary panels):
  - [x] Run ESP-NOW on the active WiFi STA/AP channel (and expose `channel` so peers can lock/scan)
  - [x] Define compact packed binary packets (`<= 64 B`, well within ESP-NOW's 250 B limit) for status broadcast, remote commands, and ACKs
  - [x] Queue incoming ESP-NOW commands safely from the WiFi callback into the main loop and persist registered peer MACs in config

### Phase 5 — Modern Multi-Page Web UI & Async HTTP/WebSocket Server
- [x] Build on `ESPAsyncWebServer` + `AsyncTCP` serving multi-page UI from `PROGMEM` with shared nav bar (`Control` | `Configuration` | `System & OTA`)
- [x] **Page 1 — Front Control Page (`/`):** target temp `-`/`+` stepper & slider, individual Pump 1 (`Off`/`Low`/`High`), Pump 2, Pump 3, Lights, Heater & Eco Mode quick toggles, live temps/state/alert banners
- [x] **Page 2 — Configuration Page (`/settings`):** WiFi settings (password write-only), ESP-NOW peers, heating envelope & calibration, Eco Mode off-peak schedule, timezone
- [x] **Page 3 — System & OTA Page (`/system`):** live WebSocket serial console (`Clear Log`), local `.bin` upload + remote OTA, diagnostics, and factory reset
- [x] Maintain backwards-compatible REST API endpoints (`GET /status.html?action=status`, `/pump1lo`, `/pump2`, `/pump3`, `/light`, `POST /saveCfg`, `POST /serial`) alongside `/api/status`, `/api/config`, `/api/control`, `/api/logs`, and `POST /update`
- [x] Add **WebSocket (`/ws`)** for real-time status & serial console streaming (eliminates polling lag and fixes the `setInterval` leak)

### Phase 6 — OTA Updates & Diagnostics
- [x] Enable `ArduinoOTA` (`HotTub_<MAC4>`) with safe pre-update hook (immediately turn OFF all relays before flashing)
- [x] Add direct browser firmware upload (`POST /update` via `Update.h`) — reliable fallback when remote OTA server is offline
- [x] Restore configurable HTTP pull OTA (`checkupdate` / `firmwareupgrade`) pointing to configurable server URL (`http://hottub.automation.itwizard.ca/firmware/hottub/...`) with `HTC_YYYYMMDDHHMM` timestamp version compare
- [x] Harden OTA against unstable internet / bricks: verify `0xE9` magic byte + `Content-Length` + pre-OTA relay cutoff before `Update.end()`, set HTTP timeouts
- [x] Add Safe Mode / Crash Reason logging (`esp_reset_reason()`) on boot so brownouts or watchdog resets are visible in logs

### Phase 7 — Bench Verification & Hardware Sign-Off (Before Connecting to Hot Tub!)
- [ ] **Sensor Fault Test:** Disconnect `TEMP_SENSOR_1` and `TEMP_SENSOR_2` individually → verify heater immediately locks out and refuses to turn ON
- [ ] **Pump 1 Break-Before-Make Test:** Toggle `LOW ↔ HIGH` with oscilloscope/logic analyzer/LEDs → verify `200 ms` dead-time with both relays LOW
- [ ] **Heater Cycle Test:** Simulate water temp `< target - 1°C` → verify 10 s Pump 1 LOW pre-purge → heater relays ON → simulate reaching target → heater OFF → 30 s cooldown → Pump 1 OFF
- [ ] **Manual Override During Cooldown Test:** Turn Pump 1 HIGH during cooldown → verify pump stays ON after 30 s
- [ ] **Overheat & Hi-Limit Test:** Simulate `>45°C` on Sensor 1 and `>48°C` on Sensor 2 → verify immediate cutoff, Pump 1 LOW forced ON, lights blinking, fault latched across checks until cleared
- [ ] **Freeze Protection Test:** Simulate `<4°C` → verify `freezing: true`, Pump 1 LOW forced ON, recovery above `8°C`
- [ ] **Soak Test (24h+):** Run continuous Web UI + `[STATUS]` broadcast → verify free heap stays flat (zero memory leak) and WiFi auto-recovers after router reboot
- [ ] **Integration Test:** Verify `Serial2` `[STATUS]` telemetry and command ingestion with `cyd_display/` and `switch_top_controller/`

---

### Phase 8 — CYD Display (`cyd_display/` — `ESP32-2432S028`, MAC `04:83:08:40:F7:9C`)
- [x] See `./documents/cyd_display_spec.md` for full UI & transport spec
- [x] Build `cyd_display/` matching `images/legacy.jpg` main screen (`Water temperature`, `Target temperature -/+`, `Clock`, `pump1`/`pump2`/`pump3`/`lights`, Heater/Eco/Fault badges)
- [x] Implement **Rotate 180°** button (top-left circular arrows) flipping TFT & touch calibration (`rotation 1 ↔ 3`, persisted)
- [x] Implement **Settings & Control Panel** screen (top-right gear icon) for transport mode, Eco/Heater toggles, Clear Fault, IP/WiFi/ESP-NOW config, and brightness
- [x] Implement **WiFi Scanner + On-Screen Virtual Keyboard** on CYD (when connected over Serial, scan nearby SSIDs using the CYD's WiFi card, tap password field to open QWERTY touch keyboard, and provision `main_controller` via `setwifiname` / `setwifipassword` / `connectwifi`)
- [x] Support all 3 transports to `main_controller/`: **Serial (Legacy 4-pin `UART0` ↔ `UART2`)**, **ESP-NOW** (`EspNowStatusPacket`/`EspNowCmdPacket`), and **WiFi HTTP** (`/api/status` + `/api/control`)
- [x] Export compiled binaries to `./web_flasher/firmware/cyd_display/` and update `./web_flasher/manifests/cyd_display.json`

---

## 4. Open Design Decisions to Confirm Before Coding
1. **Build Tooling:** Stay with `arduino-cli` / Arduino IDE (already installed locally) or switch to PlatformIO?
2. **Sensor 2 Wiring:** Will both NTC thermistors be connected in production (enabling strict dual-sensor hi-limit + delta safety), and do we want a compile-time/CLI bench-test override for Sensor 2 while testing on the desk?
3. **Relay Module Polarity:** Confirm whether your relay board is **Active HIGH** (as in `Original_code`) or Active LOW (some optocoupled relay modules invert logic).
4. **OTA Hosting:** Keep self-hosted `http://hottub.automation.itwizard.ca/firmware/hottub/`, switch back to GitHub Releases, or rely primarily on Web UI upload + `ArduinoOTA`?
5. **External Display / Topside Panel Protocol:** Keep the exact `115200` UART2 `[STATUS] {...}` JSON format for `cyd_display/` and `switch_top_controller/`, or redesign it cleanly now while both companion folders are still empty?
