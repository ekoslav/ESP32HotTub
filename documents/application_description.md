# Hot Tub Main Controller — Full Application Description

> **Scope:** Main ESP32-WROOM-32 controller firmware (`main_controller/`) replacing the failed logic board of a **Balboa EL2000** hot tub controller, while providing clean wired (`UART2`) and wireless (`HTTP` / `WebSocket`) interfaces for the companion `cyd_display/` and `switch_top_controller/` modules.
>
> **Status:** Specification Draft for Review & Sign-Off (prior to coding).

---

## 1. System Overview & Architecture

The Hot Tub Controller system consists of up to three cooperating modules, with the **Main Controller (`main_controller/`)** acting as the single source of truth for all hardware relays, temperature sensing, safety interlocks, configuration storage, networking, and telemetry.

```mermaid
flowchart LR
    subgraph Tub["Balboa EL2000 Power & Relay Board"]
        R1["Pump 1 Low / High Relays"]
        R2["Pump 2 & Pump 3 Relays"]
        R3["Tub Light Relay"]
        RH["Dual Heater Relays (Red L1 + Black L2)"]
        S1["NTC Sensor 1 (Inlet Water)"]
        S2["NTC Sensor 2 (Heater Outlet)"]
        SPK["Piezo / Speaker"]
    end

    subgraph MCU["Main Controller (ESP32-WROOM-32)"]
        CORE["Safety & Heater FSM + Relay Interlocks"]
        CFG["Persistent Config (LittleFS / NVS)"]
        NET["WiFi STA/AP + NTP + mDNS + OTA"]
        WEB["Async Web UI + REST + WebSocket"]
        PROTO["Unified CLI & Telemetry Protocol"]
        ESPNOW["ESP-NOW Peer Bridge"]
    end

    S1 --> CORE
    S2 --> CORE
    CORE --> R1 & R2 & R3 & RH & SPK
    CORE <--> CFG
    CORE <--> PROTO
    CORE <--> WEB
    CORE <--> ESPNOW
    NET <--> WEB
    NET -.->|"Same WiFi Channel"| ESPNOW

    PROTO <-->|"UART0 (USB 115200)"| USB["USB Debug & CLI"]
    PROTO <-->|"UART2 (GPIO 16/17, 115200)"| TOP["Top Controller (Wired)"]
    ESPNOW <-->|"ESP-NOW (2.4 GHz)"| EXTRA["Additional Controllers (CYD Display / Wireless Remotes)"]
    WEB <-->|"HTTP / WebSocket (Port 80)"| USER["Phone / Browser UI"]
```

### Core Design Principles
1. **Safety First, Always Non-Blocking:** All sensor reads, safety checks, relay switching, heater state transitions, and audio alerts run continuously in a non-blocking loop protected by the ESP32 Hardware Task Watchdog (`esp_task_wdt`). WiFi outages, NTP delays, browser disconnects, or buzzer tones must **never** pause safety supervision.
2. **Fail-Safe Defaults:** On power-up, brownout, crash, OTA start, or critical fault, both heater relays default to `OFF` (`LOW`).
3. **Separation of Manual vs. Automatic Demand:** Automatic subsystems (heating, post-heat cooldown, freeze protection, scheduled filter cycles) never cancel a user's manual pump/light request, and manual requests cannot violate heater safety interlocks.
4. **Bench-Test Safe:** All safety interlocks are **enabled by default** for production hardware; an explicit opt-in **Bench Simulation Mode** allows overriding sensor temperatures via CLI on a fresh desk ESP32 without bypassing production safety logic.

---

## 2. Hardware Interface Specification

### 2.1 Target MCU
- **Board:** ESP32-WROOM-32 (`ESP32-D0WD-V3`, dual-core 240 MHz, 4 MB Flash, 40 MHz crystal, factory eFuse Vref calibration).
- **Development Rule:** Keep the existing bench reference ESP32 (`MAC 3C:8A:1F:A4:09:30`, `192.168.6.131`) completely untouched; all development and flashing targets a separate fresh ESP32 board.

### 2.2 GPIO Pin Assignment
| Logical Name | GPIO | Mode | Balboa Wire / Function | Hardware Notes |
| :--- | :---: | :---: | :--- | :--- |
| `PIN_RELAY_PUMP1_LO` | `13` | `OUTPUT` | Pump 1 Low Speed (Orange) | Mutually exclusive with `PIN_RELAY_PUMP1_HI` |
| `PIN_RELAY_PUMP1_HI` | `12` | `OUTPUT` | Pump 1 High Speed (Red) | **MTDI boot strapping pin** — external circuit must not pull HIGH at reset |
| `PIN_RELAY_PUMP2` | `14` | `OUTPUT` | Pump 2 Jets (Green) | Single-speed jet pump |
| `PIN_RELAY_PUMP3` | `27` | `OUTPUT` | Pump 3 Jets / Blower (Purple) | Single-speed auxiliary pump |
| `PIN_RELAY_LIGHT` | `25` | `OUTPUT` | Spa Light (Brown) | Also used as visual blink indicator during Overheat lockout |
| `PIN_RELAY_HEATER_RED` | `32` | `OUTPUT` | Heater L1 Relay (Blue) | Always switched in tandem with `PIN_RELAY_HEATER_BLACK` |
| `PIN_RELAY_HEATER_BLACK` | `33` | `OUTPUT` | Heater L2 Relay (Yellow) | Dual-pole isolation for 240V heating element |
| `PIN_SPEAKER` | `2` | `OUTPUT` | Piezo / Speaker+ (GND return) | **Boot strapping pin** — must stay LOW/floating on boot |
| `PIN_TEMP_SENSOR_1` | `36` (VP) | `ANALOG IN` | Inlet / Water NTC (ADC1_CH0) | 10kΩ NTC (B=3950) + 10kΩ divider to 3.3V |
| `PIN_TEMP_SENSOR_2` | `39` (VN) | `ANALOG IN` | Outlet / Heater Tube NTC (ADC1_CH3) | 10kΩ NTC (B=3950) + 10kΩ divider to 3.3V |
| `PIN_UART0` (USB) | `1/3` | `UART0` | USB-UART Debug & CLI (115200 8N1) | Dedicated to PC/USB serial only |
| `PIN_UART2_RX` | `16` | `UART2 RX` | Top Controller RX (115200 8N1) | Single dedicated UART for wired top controller |
| `PIN_UART2_TX` | `17` | `UART2 TX` | Top Controller TX (115200 8N1) | Broadcasts `[STATUS]` JSON & command replies to top controller |

- **Relay Polarity:** Configurable compile-time constant `RELAY_ACTIVE_LEVEL` (default `HIGH`, matching the existing Balboa EL2000 driver board).

---

## 3. Functional Logic & Control Rules

### 3.1 Temperature Sensing & Calibration
- **ADC Acquisition:** Sample both `PIN_TEMP_SENSOR_1` and `PIN_TEMP_SENSOR_2` every **500 ms** using `analogReadMilliVolts()` (`ADC_11db` attenuation) to leverage ESP32 factory eFuse calibration. Take multiple samples per tick (e.g. 9 samples) and apply median/trimmed mean to reject switching noise.
- **Thermistor Conversion (Steinhart-Hart B-Parameter):**
  - Voltage divider: $R_{\text{ntc}} = R_{\text{series}} \cdot \frac{V_{\text{adc}}}{V_{\text{ref}} - V_{\text{adc}}}$ where $R_{\text{series}} = 10000\,\Omega$, $V_{\text{ref}} = 3300\,\text{mV}$ (configurable if resistor topology differs).
  - Temperature: $T(^\circ\text{C}) = \frac{1}{\frac{\ln(R_{\text{ntc}} / 10000)}{3950} + \frac{1}{298.15}} - 273.15 + \text{offset}$.
- **Rolling Window & Instant Fast Path:**
  - Maintain a **10-second rolling average** (`avgTemp1`, `avgTemp2`) for stable thermostat switching (eliminating relay chatter).
  - Use **instant filtered readings** (`instTemp1`, `instTemp2`) every 500 ms for emergency overheat, hi-limit, and sensor-fault checks.
  - Compute `sensorDelta = avgTemp2 - avgTemp1` (or signed difference clearly documented as `outlet - inlet`, plus `inlet - outlet` compatibility note) to monitor temperature rise across the heater tube.
- **Calibration:** `calibratesensor1 <actual_c>` and `calibratesensor2 <actual_c>` compute `offset = actual_c - raw_temp` (rejecting calibration if raw sensor is faulted) and persist to storage.
- **Bench Simulation Mode (Opt-In, WiFi-Controllable):** CLI/Web commands `simtemp <t1> <t2>` / `simtemp off` and `simfault <sensor1|sensor2|off>` inject virtual temperatures or sensor faults over WiFi for remote EL2000 bench testing without touching physical wiring. Disabled automatically on every reboot so it can never be left active in production.

### 3.2 Relay Arbitration & Pump 1 Break-Before-Make
Each output relay is driven by an arbitrator combining **manual user requests** and **automatic subsystem demands**:
- **Pump 1 (`OFF` / `LOW` / `HIGH`):**
  - **Demand Priority (highest to lowest):**
    1. `OVERHEAT_COOLING` → forces at least `LOW` (allows `HIGH` if manually requested, never `OFF`).
    2. `HEATER_ACTIVE` (`PRE_PURGE` / `HEATING` / `COOLDOWN`) → forces at least `LOW` (user cycling toggles `LOW ↔ HIGH`, never `OFF`).
    3. `FREEZE_PROTECT` → forces at least `LOW`.
    4. `FILTER_CYCLE` → requests `LOW`.
    5. `MANUAL` → user cycles `OFF → LOW → HIGH → OFF` (when heater/safety do not require flow).
  - **Break-Before-Make Dead-Time (200 ms):** Whenever transitioning `LOW → HIGH` or `HIGH → LOW`, turn **both** `PIN_RELAY_PUMP1_LO` and `PIN_RELAY_PUMP1_HI` `LOW` and wait **200 ms** before energizing the target winding. This prevents simultaneous dual-winding energization across mechanical relay release time.
  - **Manual Timeout (Optional, Configurable):** Auto-turn off manual jet pumps (`Pump 1 HIGH`, `Pump 2`, `Pump 3`) after e.g. 20–30 minutes and manual lights after 60 minutes (set `0` to disable).
- **Pump 2 & Pump 3:** Independent `OFF`/`ON` toggles (plus optional brief freeze-protection pulse cycling).
- **Lights:** Tracked cleanly via `manualLightOn`. During active overheat lockout, lights blink on a 2-second non-blocking timer; when overheat clears, lights restore to `manualLightOn`.

```mermaid
stateDiagram-v2
    [*] --> P1_OFF
    P1_OFF --> P1_LOW : Demand LOW / User Cycle
    P1_LOW --> P1_DEAD_TO_HI : Demand HIGH / User Cycle
    P1_DEAD_TO_HI --> P1_HIGH : 200ms Dead-Time Elapsed
    P1_HIGH --> P1_DEAD_TO_LO : Demand LOW (Heater/Safety Active)
    P1_DEAD_TO_LO --> P1_LOW : 200ms Dead-Time Elapsed
    P1_HIGH --> P1_OFF : User Cycle (No Auto Demand)
    P1_LOW --> P1_OFF : No Demand Remaining
```

### 3.3 Heater Finite State Machine (FSM)
```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> DISABLED : heaterDisabled == true
    DISABLED --> IDLE : heaterDisabled == false
    IDLE --> PRE_PURGE : avgTemp1 < (targetTemp - 1.0) & Safe
    PRE_PURGE --> HEATING : Pump1 running >= 10s & Safe
    PRE_PURGE --> IDLE : Call for heat cleared
    HEATING --> COOLDOWN : avgTemp1 >= (targetTemp - 0.5) OR heaterDisabled
    COOLDOWN --> IDLE : 30s elapsed
    COOLDOWN --> PRE_PURGE : New heat demand (if Pump1 already running >= 10s, skips to HEATING)
    IDLE --> FAULT_LOCKOUT : Safety Fault
    PRE_PURGE --> FAULT_LOCKOUT : Safety Fault
    HEATING --> FAULT_LOCKOUT : Safety Fault
    COOLDOWN --> FAULT_LOCKOUT : Safety Fault
    FAULT_LOCKOUT --> IDLE : Fault cleared + explicit reset (clearfault / UI Reset)
```

- **Target Temperature Bounds & Heating Envelope:**
  - Configurable `minTargetTemp` / `maxTargetTemp` within hard safety limits (`10.0 °C` to `41.0 °C`, default `38.0 °C`).
  - Configurable hysteresis envelope: `heatOnOffset` (default `1.0 °C` — heat ON when `avgTemp1 < effectiveTarget - heatOnOffset`) and `heatOffOffset` (default `0.5 °C` — heat OFF when `avgTemp1 >= effectiveTarget - heatOffOffset`).
- **Pre-Purge Flow Verification:** Require Pump 1 (`LOW` or `HIGH`) running continuously for **10 seconds** before closing `PIN_RELAY_HEATER_RED` and `PIN_RELAY_HEATER_BLACK`.
- **Post-Heat Cooldown:** After opening both heater relays, maintain automatic Pump 1 `LOW` demand for **30 seconds** to flush residual heat from the heater tube. Because demand is arbitrated, if the user manually has Pump 1 on `HIGH`, cooldown expiration does **not** shut off the user's pump.

### 3.4 Safety Interlocks & Fault Protection
All safety checks run every **500 ms** on instant readings (and verify against averaged readings):

| Fault Condition | Trigger Threshold | Immediate Action | Latch / Recovery Behavior |
| :--- | :--- | :--- | :--- |
| **Sensor 1 Fault** (`FAULT_SENSOR1`) | ADC `< 50 mV` (open) or `> 3200 mV` (short), `NaN`, or outside `-10..85 °C` | Cut heater relays immediately; enter `FAULT_LOCKOUT` | Latched until sensor returns valid + explicit fault reset (or configurable auto-recover on valid boot) |
| **Sensor 2 Fault** (`FAULT_SENSOR2`) | ADC `< 50 mV` or `> 3200 mV`, `NaN`, or outside `-10..85 °C` | Cut heater relays immediately; enter `FAULT_LOCKOUT` | Same as Sensor 1 (overrideable only via explicit bench `simtemp` mode) |
| **Water Overheat** (`FAULT_OVERHEAT`) | `instTemp1 > 44.0 °C` (configurable, e.g. `44–45 °C`) | Cut heater relays; force Pump 1 LOW ON; blink lights every 2 s; sound overheat alarm; enter `FAULT_LOCKOUT` | Persisted latch; Pump 1 cooling continues until `instTemp1 < 42.0 °C`; heater stays locked out until user clears fault |
| **Heater Outlet Hi-Limit** (`FAULT_HILIMIT`) | `instTemp2 > 48.0 °C` | Cut heater relays; force Pump 1 LOW ON; blink lights + alarm; enter `FAULT_LOCKOUT` | Latched until `instTemp2 < 44.0 °C` + explicit fault clear |
| **Low-Flow / Dry-Fire Delta** (`FAULT_LOW_FLOW`) | While `HEATING` for `> 5 s`, `(instTemp2 - instTemp1) > 6.0 °C` | Cut heater relays; keep Pump 1 LOW ON (cooldown); enter `FAULT_LOCKOUT` | Protects against airlock, clogged filter, or failed pump impeller; requires explicit fault clear |
| **Freeze Protection** (`freezing` flag, non-lockout) | `avgTemp1 <= 4.0 °C` (or `instTemp1 <= 4.0 °C`) | Set `freezing = true`; force Pump 1 LOW ON; optionally pulse Pump 2 & 3 briefly (e.g. 60 s every 15 min); request emergency heat if heater not faulted | Auto-clears when `avgTemp1 >= 8.0 °C` |
| **OTA Pre-Update Safety** | Before `ArduinoOTA` / HTTP OTA / Web Upload starts | Immediately open both heater relays (`LOW`) and stop heater FSM | Prevents heater staying energized during reboot/flash |
| **Hardware Watchdog** | Main loop stalled `> 10 s` | ESP32 hardware reset; relays boot `LOW`; reset reason logged | Recorded in diagnostics (`esp_reset_reason()`) |

### 3.5 Economy ("Eco") Mode & Scheduled Filter Cycles
- **Economy ("Eco") Mode (Time-of-Use Electricity Optimization):**
  - Uses NTP-synced local time (with automatic DST via POSIX TZ) to align heavy heating with off-peak / cheaper electricity hours.
  - **Built-in Ontario / Alectra Utilities (OEB RPP) TOU Preset + Custom Window Mode:**
    - **Alectra / Ontario TOU Mode (`ecoProfile = ONTARIO_TOU`):** Automatically computes `OFF_PEAK`, `MID_PEAK`, or `ON_PEAK` locally from NTP date/time (no fragile HTML scraping needed):
      - **Weekends & Ontario Statutory Holidays (All Day `OFF_PEAK`):** New Year's Day, Family Day, Good Friday, Victoria Day, Canada Day, Civic Holiday, Labour Day, Thanksgiving, Christmas Day, Boxing Day.
      - **Winter (Nov 1 – Apr 30) Weekdays:** `ON_PEAK` `07:00–11:00` & `17:00–19:00`; `MID_PEAK` `11:00–17:00`; `OFF_PEAK` `19:00–07:00`.
      - **Summer (May 1 – Oct 31) Weekdays:** `MID_PEAK` `07:00–11:00` & `17:00–19:00`; `ON_PEAK` `11:00–17:00`; `OFF_PEAK` `19:00–07:00`.
      - **Configurable Eco Behavior by Tier:** Choose whether `MID_PEAK` is treated as full heat or Eco setback (e.g., heat full during `OFF_PEAK`, setback during `ON_PEAK` & optionally `MID_PEAK`).
    - **Custom Window Mode (`ecoProfile = CUSTOM`):** Manual `ecoStartHour:ecoStartMin` → `ecoEndHour:ecoEndMin` (supports overnight wrap-around such as `19:00` → `07:00`) plus `ecoWeekendsOffPeak`.
    - **Optional Remote Rate/Schedule JSON Sync:** Can optionally fetch a tiny `tou_rates.json` from your own server (`otaBaseUrl` / GitHub) if internet is available to display current ¢/kWh rates or override holidays without a firmware flash.
    - **Peak-Hour Behavior:** When `ecoEnabled == true` and current tier/window is Peak (or Mid-Peak if configured), `effectiveTarget = ecoTargetTemp` (clamped `10.0 – 41.0 °C`) instead of full `targetTemp`.
    - **Safety & Fallback:** **Freeze Protection always overrides Eco Mode.** If NTP time is not yet synced, Eco time-windowing safely defaults to normal `targetTemp` so the tub never cools unexpectedly.
- **Scheduled Filter Cycles (Optional / Configurable):**
  - Uses NTP-synced local time (when available) to run configurable daily circulation windows (e.g., Filter 1 & Filter 2: start hour/minute + duration in minutes) by asserting automatic Pump 1 `LOW` demand (can also be scheduled during off-peak hours).
  - Gracefully skipped if NTP time has not yet synced (never prevents manual or thermostat operation).

### 3.6 Non-Blocking Audio Feedback
All tones are queued through a non-blocking `buzzer` state machine (`millis()`-driven, zero `delay()`):
- **Startup Chime:** `880 Hz → 1320 Hz → 1760 Hz` (150 ms notes)
- **Button / Command Ack:** Single `1000 Hz` beep (80–100 ms)
- **WiFi Connected (STA):** Double `1000 Hz` beep
- **WiFi AP Fallback Mode:** Triple slow `800 Hz` beep
- **Overheat / Critical Fault Alarm:** Periodic `2000 Hz` pulse synced with light blink (mutable via CLI/UI while keeping lockout active)

---

## 4. Configuration, Networking & Time

### 4.1 Persistent Storage (LittleFS `/config.json` or NVS)
| Key | Type | Default | Constraints / Notes |
| :--- | :---: | :---: | :--- |
| `ssid` | `string` | `""` | WiFi STA SSID (max 32 chars) |
| `password` | `string` | `""` | WiFi STA password (never echoed in HTML value!) |
| `targetTemp` | `float` | `38.0` | Validated `10.0 – 41.0 °C` |
| `heatOnOffset` | `float` | `1.0` | Heating ON threshold below `effectiveTarget` (`0.2 – 3.0 °C`) |
| `heatOffOffset` | `float` | `0.5` | Heating OFF threshold below `effectiveTarget` (`0.0 – 1.5 °C`, `< heatOnOffset`) |
| `ecoEnabled` | `bool` | `false` | Enable Economy time-of-use heating schedule |
| `ecoProfile` | `enum` | `ONTARIO_TOU` | `ONTARIO_TOU` (Alectra/OEB Winter+Summer+Holidays) or `CUSTOM` |
| `ecoHeatOnMidPeak` | `bool` | `false` | If `false`, Mid-Peak also uses `ecoTargetTemp`; if `true`, only On-Peak sets back |
| `ecoTargetTemp` | `float` | `32.0` | Reduced target temperature during peak electricity hours (`10.0 – 41.0 °C`) |
| `ecoStartHour` / `Min` | `uint8` | `19:00` | Off-peak (cheap) window start time (local time) |
| `ecoEndHour` / `Min` | `uint8` | `07:00` | Off-peak (cheap) window end time (supports overnight wrap) |
| `ecoWeekendsOffPeak` | `bool` | `true` | Treat Sat/Sun as off-peak all day |
| `sensor1Offset` | `float` | `0.0` | Validated `-10.0 – +10.0 °C` |
| `sensor2Offset` | `float` | `0.0` | Validated `-10.0 – +10.0 °C` |
| `heaterDisabled` | `bool` | `false` | Manual heater disable toggle |
| `timezone` | `string` | `"America/Toronto"` | Mapped internally to POSIX TZ rule for automatic DST |
| `otaUrl` | `string` | `"http://hottub.automation.itwizard.ca/firmware/hottub/"` | Base URL for `htc_version.txt` & `htc_firmware.bin` |
| `faultLatched` | `uint8` | `0` | Persists critical fault lockout bitmask across unexpected reboots |
| `filterCycles` | `array` | `[]` | Optional daily filter start/duration schedules |
| `espnowPeers` | `array` | `[]` | Registered peer MAC addresses for ESP-NOW controllers (up to 6–10 peers) |

### 4.2 Device Identity (MAC Extraction), WiFi Manager, Captive Portal & Time Sync
- **MAC Address Extraction & Derived Identifiers:**
  - During `networkInit()`, after `WiFi.mode(WIFI_STA)` initializes the WiFi radio/adapter, extract the 6-byte hardware STA MAC via `WiFi.macAddress(mac)` (logging `[DEBUG]: MAC Address: XX:XX:XX:XX:XX:XX`).
  - Format and cache:
    - **Full MAC string (`macStr`):** `XX:XX:XX:XX:XX:XX` (used in `[STATUS]` `"MAC"` field, diagnostics, and ESP-NOW peer identification).
    - **Device Hostname / AP SSID (`hostname`):** `HotTub_<MAC[4]:02X><MAC[5]:02X>` (e.g., `HotTub_0930` for `3C:8A:1F:A4:09:30`).
  - **Ordering Fix vs. Legacy Code:** Call `WiFi.setHostname(hostname)` **before** `WiFi.begin()` (the original code called `WiFi.begin()` first, which could send the default `espressif` hostname in the initial DHCP request).
  - The same `HotTub_<MAC4>` string is reused as the **SoftAP SSID** (`WiFi.softAP(hostname, "admin1234")`) and optionally as the mDNS instance/hostname (`HotTub_<MAC4>.local` / `HotTubOTA.local`).
- **Non-Blocking STA Connection:** Attempts WiFi connection in background without blocking safety/heater control.
- **SoftAP Captive Portal Fallback:** If no SSID is configured or STA fails to connect after 30 s, starts SoftAP (`HotTub_<MAC4>` / `admin1234`, or `WIFI_AP_STA` when ESP-NOW is active) + wildcard `DNSServer` (port 53) while periodically retrying STA in the background (e.g. every 5 minutes).
- **NTP & Local Time:** Configures `configTzTime(posixTz, "pool.ntp.org", "time.nist.gov")` once STA has IP. Supports all 14 Canadian timezones + `UTC` from the live UI with automatic DST conversion.
- **mDNS:** Advertises `HotTubOTA.local` and `HotTub_<MAC4>.local` (`_http._tcp` port 80).

---

## 5. Communication Interfaces & Protocols

### 5.1 Multi-Page Web UI, REST API & WebSocket (Port 80 via `ESPAsyncWebServer`)
Clean, mobile-friendly, responsive multi-page web application with shared navigation bar (`Control` | `Configuration` | `System & OTA`) and live WebSocket updates (no full-page reloads on button clicks):

- **Page 1 — Device Control (`GET /`):**
  - **Temperature & Status Hero Card:** Large current water temp (`ct`), outlet temp (`t2`), sensor delta, active **Target Temp** with `-` / `+` stepper & slider, **Heater FSM State** badge (`IDLE`, `PRE_PURGE`, `HEATING`, `COOLDOWN`, `DISABLED`, `LOCKOUT`), and **Eco Mode** active/off-peak indicator.
  - **Alert Banners:** Prominent Overheat, Freeze Protection, or Fault Lockout banner with a `Clear Fault` action button.
  - **Individual Equipment Controls:**
    - **Pump 1** (`Off` / `Low` / `High` segmented state indicator + cycle/select control)
    - **Pump 2** (`On` / `Off` toggle)
    - **Pump 3** (`On` / `Off` toggle)
    - **Lights** (`On` / `Off` toggle)
    - **Quick Modes:** `Heater Enable/Disable` toggle & `Eco Mode` toggle.
- **Page 2 — Configuration (`GET /settings`):**
  - **WiFi & Network:** SSID, Password (write-only — blank preserves existing), Hostname (`HotTub_<MAC4>`), IP/RSSI, `Save & Reconnect` button, ESP-NOW peer list (`Add` / `Remove` MAC + active WiFi channel).
  - **Heating Envelope & Calibration:** Min/Max target limits, hysteresis (`heatOnOffset` / `heatOffOffset`), Sensor 1 & Sensor 2 1-point calibration.
  - **Economy ("Eco") Schedule:** Enable toggle, Peak/Eco target temp (`ecoTargetTemp`), Off-Peak Start/End time pickers, `Weekends All Off-Peak` toggle.
  - **Time & Filter Cycles:** 15-option Canadian/UTC timezone dropdown + daily filter cycle start/duration settings.
- **Page 3 — System, Console & OTA (`GET /system`):**
  - **Live Serial Console:** Color-coded log stream (`[ERROR]`, `[EMERGENCY]`, `[DEBUG]`, `[UPDATE]`, `[INFO]`) over WebSocket, command input box, `Clear Log`.
  - **Firmware Update:** Local `.bin` drag-and-drop/file upload (`POST /update`) with progress bar + Remote `Check for Update` / `Upgrade Firmware`.
  - **Diagnostics:** Firmware version (`HTC_YYYYMMDDHHMM`), local time, uptime, free heap, reset reason, bench `simtemp` tool, and `Factory Reset` (with confirmation).

- **REST Endpoints (Backwards-Compatible + Clean v2 API):**
  - `GET /status.html?action=status` & `GET /api/status` — JSON telemetry snapshot.
  - `GET /api/config` & `POST /api/config` — Read/update full config (password masked on GET).
  - `GET /pump1lo`, `GET /pump2`, `GET /pump3`, `GET /light` — Legacy single-click toggles (kept for compatibility).
  - `POST /api/control` — Structured JSON control (`{"pump1":"low"|"high"|"off"|"cycle", "pump2":bool, "pump3":bool, "lights":bool, "targetTemp":float, "heaterDisabled":bool, "ecoEnabled":bool, "clearFault":true}`).
  - `POST /saveCfg` — Legacy JSON config update (kept for compatibility; validates all inputs, saves atomically).
  - `POST /serial` — Executes CLI command and returns only the command's response.
  - `GET /api/logs` & `DELETE /api/logs` — Circular log ring buffer snapshot / clear.
  - `POST /update` — Multipart `.bin` firmware upload via `Update.h` (turns relays OFF first).
- **WebSocket (`ws://<ip>/ws`):**
  - Pushes real-time status JSON on state change and every 2–5 s, plus live log lines to connected browsers (eliminates polling jitter and timer leaks).

### 5.2 Wired UART2 Protocol (Single Top Controller Link)
`UART0` (`Serial`) is reserved exclusively for USB serial debugging and CLI access. A single dedicated hardware UART—`UART2` (`Serial2`, `RX=16, TX=17`, `115200 8N1`)—handles wired communication with the top controller (`switch_top_controller/`).

- **Periodic & Event-Driven `[STATUS]` Telemetry Broadcast (every 10 s + immediately on relay/fault/temp-target change):**
  ```json
  [STATUS] {"datetime":"2026-12-07T22:35:27","heater":true,"heaterState":"HEATING","heaterDisabled":false,"overheat":false,"freezing":false,"fault":"NONE","lights":false,"ct":37.4,"t2":39.1,"tt":38.0,"wifimode":"ST","ssid":"MyWiFi","ip":"192.168.6.131","sensordelta":1.7,"timestamp":30011,"pump1":"low","relay_pump1_lo":1,"relay_pump1_hi":0,"relay_pump2":0,"relay_pump3":0,"relay_light":0,"relay_heater_red":1,"relay_heater_black":1,"version":"HTC_202505262130","timezone":"America/Toronto","MAC":"3C:8A:1F:A4:09:30"}
  ```
  *(Preserves all 22 keys from `HTC_202505262130` while adding `heaterState`, `fault`, `t2`, and `pump1` for richer client UIs.)*

- **CLI Command Set (accepted on USB `Serial`, `Serial2`, and HTTP `POST /serial`):**
  | Command | Arguments | Behavior |
  | :--- | :--- | :--- |
  | `help` | *(none)* | List all supported commands and usage |
  | `status` | *(none)* | Immediately emit current `[STATUS]` JSON |
  | `getconfig` | *(none)* | Print current config (with password masked) |
  | `settargettemperature` | `<10.0..41.0>` | Update & persist `targetTemp` |
  | `pump1` | `off \| low \| high \| cycle` | Set or cycle Pump 1 (respects safety interlocks) |
  | `pump2` | `on \| off \| toggle` | Control Pump 2 |
  | `pump3` | `on \| off \| toggle` | Control Pump 3 |
  | `lights` | `on \| off \| toggle` | Control tub lights (updates `manualLightOn`) |
  | `disableheater` | `on \| off` | Enable or disable heater & persist |
  | `ecomode` | `on \| off` | Enable or disable Economy time-of-use mode & persist |
  | `clearfault` | *(none)* | Clear latched safety lockout (only if fault condition is currently resolved) |
  | `calibratesensor1` | `<measured_c>` | Calibrate Sensor 1 offset & persist |
  | `calibratesensor2` | `<measured_c>` | Calibrate Sensor 2 offset & persist |
  | `setwifiname` | `<ssid>` | Update & persist WiFi SSID |
  | `setwifipassword` | `<password>` | Update & persist WiFi password |
  | `connectwifi` | *(none)* | Trigger non-blocking WiFi reconnect |
  | `settimezone` | `<IANA_name>` | Validate, apply POSIX TZ, and persist |
  | `espnowadd` | `<AA:BB:CC:DD:EE:FF>` | Register & persist an ESP-NOW peer MAC address |
  | `espnowdel` | `<AA:BB:CC:DD:EE:FF>` | Remove a registered ESP-NOW peer MAC address |
  | `espnowlist` | *(none)* | List registered ESP-NOW peers and active WiFi channel |
  | `checkupdate` | *(none)* | Query remote `htc_version.txt` and compare against running version |
  | `firmwareupgrade` | *(none)* | Cut heater, download & flash remote `htc_firmware.bin`, reboot |
  | `simtemp` | `<t1> <t2> \| off` | **Bench test only (WiFi/Serial):** inject simulated sensor temperatures (clears on reboot) |
  | `simfault` | `sensor1 \| sensor2 \| off` | **Bench test only (WiFi/Serial):** inject simulated open/short sensor fault (clears on reboot) |
  | `reboot` | *(none)* | Safely shut off relays and restart ESP32 |
  | `factoryreset` | `CONFIRM` | Wipe stored config back to safe defaults and reboot |

### 5.3 ESP-NOW Wireless Bridge (Additional Controllers)
Allows low-latency, router-independent communication with additional ESP32 controllers (such as `cyd_display/`, wireless topside panels, or auxiliary remotes) without consuming extra hardware UARTs.

- **WiFi Coexistence & Channel Sync:**
  - Runs alongside `WIFI_STA` (or `WIFI_AP_STA` during SoftAP fallback) on the **same WiFi channel** as the active STA/AP interface.
  - Exposes the active WiFi channel (`channel` field in status/beacon) so remote ESP-NOW nodes can lock onto or scan for the main controller's channel automatically.
- **Packet Design (`<= 250 bytes` ESP-NOW frame limit):**
  - Uses a compact fixed binary struct (with magic header, protocol version, sequence number, and CRC/validation) rather than verbose JSON so full status fits comfortably in a single `< 64-byte` ESP-NOW frame:
    - **Telemetry Packet (`MSG_STATUS`, Main → Peers):** `ct`, `t2`, `tt`, `pump1` (`0/1/2`), `pump2`, `pump3`, `lights`, `heaterState`, `heaterDisabled`, `overheat`, `freezing`, `faultMask`, `wifiChannel`, `timestamp`.
    - **Command Packet (`MSG_CMD`, Peer → Main):** `cmdType` (`SET_TEMP`, `CYCLE_PUMP1`, `TOGGLE_PUMP2`, `TOGGLE_PUMP3`, `TOGGLE_LIGHT`, `DISABLE_HEATER`, `CLEAR_FAULT`, `PING`), `floatValue` / `boolValue`, `seq`.
    - **Ack / Pong Packet (`MSG_ACK`, Main → Peer):** Echoes `seq` + `ok` / error code + current `HeaterState`.
- **Peer Management & Security:**
  - Supports registered unicast peers (`espnowPeers` persisted in config) and optional broadcast discovery/beacon when pairing a new controller.
  - Commands received via ESP-NOW route through the exact same relay/heater/safety arbitration as `UART2` and the Web UI, and trigger an immediate status broadcast on success.

---

## 6. OTA Firmware Update Mechanisms & Anti-Brick Safeguards
1. **LAN `ArduinoOTA` (`HotTubOTA`):** Standard network flashing from `arduino-cli` / IDE; pre-start callback immediately cuts all relays.
2. **Web Browser `.bin` Upload (`POST /update`):** Works completely offline on local LAN with progress feedback and size/magic-byte validation.
3. **Remote HTTP Pull OTA (`checkupdate` / `firmwareupgrade`):** Checks configured `otaUrl` (`htc_version.txt` / `htc_firmware.bin`), validates newer `HTC_YYYYMMDDHHMM` timestamp, cuts relays before flashing, and reboots cleanly.

### Anti-Brick & Unstable-Connection Protections
- **Download Integrity Before Commit:** HTTP pull OTA and Web Upload verify HTTP `200 OK`, exact `Content-Length`, ESP32 image magic byte (`0xE9`), and optional **MD5/SHA-256 checksum** (from `htc_version.txt` / `x-MD5` header) before `Update.end(true)` switches the active OTA partition. An interrupted or truncated download aborts cleanly without altering `otadata`.
- **Pre-OTA Relay & Watchdog Cleanup:** Immediately call `relaysAllOff()` (heater + all pumps/lights OFF) before flash erase/write to prevent power-rail brownouts or inductive relay spikes during flashing.
- **OTA Boot Rollback (`esp_ota_mark_app_valid_cancel_rollback`):** When built with bootloader rollback enabled, newly flashed firmware must survive boot + initial health checks (~15–30 s without panic/WDT reset) before marking the partition valid; otherwise the bootloader automatically reverts to the previous working firmware.
- **Boot Strapping Pin Caution:** `GPIO 12` (`RELAY_PUMP1HI`) is `MTDI` (controls flash voltage 1.8V vs 3.3V at reset) and `GPIO 2` (`SPEAKER_PIN`) affects download mode; external relay/buzzer circuitry must not pull these HIGH during reset.

### 6.1 Portable Multi-Target Chrome Web Flasher (`./web_flasher/`)
- Self-contained, relative-link ESP Web Tools page (`index.html` → `./manifests/<target>.json` → `../firmware/<target>/{bootloader,partitions,boot_app0,firmware}.bin`) supporting `main_controller`, `switch_top_controller`, and `cyd_display` (plus easy future targets) from any HTTPS subfolder alongside other projects.

---

## 7. WiFi-Only Bench Testing Workflow (Remote EL2000 Testing)
Once the fresh ESP32 receives its **initial USB flash at the computer** (with default WiFi credentials or SoftAP fallback), **all subsequent flashing, testing, fault injection, and log monitoring while plugged into the remote EL2000 bench can be done 100% over WiFi**:
1. **Remote Flashing:** Upload new firmware builds from your computer over LAN via Web UI (`POST /update`) or `ArduinoOTA` (`HotTubOTA.local`), with automatic pre-OTA relay cutoff and integrity checks.
2. **Live Remote Console & Telemetry:** View real-time `[STATUS]`, `[INFO]`, `[DEBUG]`, and `[EMERGENCY]` logs in the `/system` WebSocket console (plus `GET /api/logs` and `GET /api/status`) — identical to USB serial output.
3. **Remote Test Injection:** Trigger every test condition over WiFi via `/system` or `POST /serial`:
   - `simtemp <t1> <t2>` → test heating (`< target - 1°C`), pre-purge (10 s), cooldown (30 s), water overheat (`>44°C`), outlet hi-limit (`>48°C`), low-flow delta (`t2 - t1 > 6°C`), and freeze protection (`<=4°C`).
   - `simfault sensor1` / `simfault sensor2` → test open/shorted thermistor lockout without unplugging wires.
   - `simtemp off` / `simfault off` → return immediately to live physical EL2000 sensor readings.
4. **Post-Reboot Diagnostics:** `esp_reset_reason()` and boot logs are retained in the log ring buffer so even if a test causes a reboot/WDT reset, the reason is immediately visible over WiFi.
