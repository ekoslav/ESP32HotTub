# AI Agent Architecture & Maintenance Guide

This guide documents how the **HotTub** firmware is built, the hardware/RTOS invariants discovered during live testing, and how to safely modify, compile, flash, and test both targets.

---

## 1. Repository Structure

```text
HotTub/
├── main_controller/          # ESP32-WROOM-32 spa pack controller
│   ├── main_controller.ino   # setup()/loop(), 10s TWDT watchdog
│   ├── config.h              # Safety thresholds, timings, NTC constants, defaults
│   ├── pins.h                # GPIO map for Balboa EL2000 driver board
│   ├── types.h               # FaultMask bits, AppConfig, SystemState, HeaterState
│   ├── sensors.cpp/h         # Dual NTC ADC1 sampling (median of 9, 20-sample avg) + sim hooks
│   ├── safety.cpp/h          # Overheat, Hi-limit, Low-flow delta, Freeze, NVS-latched faults
│   ├── heater_fsm.cpp/h      # IDLE -> PRE_PURGE (10s) -> HEATING -> COOLDOWN (30s) / FAULT_LOCKOUT
│   ├── relays.cpp/h          # 200ms Pump1 LO/HI deadtime + heater interlocks
│   ├── scheduler.cpp/h       # TOU periods, Eco offset, 2 filter windows, 30m/30s Pump1 poll
│   ├── history_weather.cpp/h # 48h 15-min ring buffer (/history.bin HTH3) + Core 0 Open-Meteo task
│   ├── power_meter.cpp/h     # Relay-state wattage estimate or 60Hz RMS CT clamp sampling (GPIO 34/35)
│   ├── espnow_bridge.cpp/h   # Binary telemetry broadcast + command/peer tracking
│   ├── protocol.cpp/h        # Serial & HTTP /serial command parser (simtemp, simfault, clearfault)
│   ├── network.cpp/h         # WiFi STA/AP captive portal, mDNS, NTP, WiFi.setSleep(false)
│   ├── web_server.cpp/h      # AsyncWebServer (:80) + /ws WebSocket + /api/history + chunked PROGMEM HTML
│   ├── web_ui.h              # Embedded HTML/CSS/JS for /, /graph, /settings, /system
│   ├── ota.cpp/h             # ArduinoOTA (:3232) + HTTP pull OTA
│   ├── storage.cpp/h         # LittleFS config.json + NVS latchedFaults
│   ├── buzzer.cpp/h          # Piezo cues on GPIO 2
│   └── logger.cpp/h          # 4KB ring buffer + optional UDP Syslog
│
├── cyd_display/              # ESP32-2432S028R (2.8" CYD) touchscreen remote
│   ├── cyd_display.ino       # setup()/loop(), 10s TWDT watchdog
│   ├── config.h              # Pins (BL=21, SPK=26, LDR=34), CYD_HTTP_POLL_MS=2000, ESPNOW_MAGIC
│   ├── types.h               # TransportMode, CydScreen, CydConfig, TubStatus, ESP-NOW packets
│   ├── storage.cpp/h         # LittleFS /cyd_config.json persistence
│   ├── transport.cpp/h       # Serial + ESP-NOW (queue + ch scan) + Core 0 HTTP worker task
│   ├── touch_xpt2046.cpp/h   # Separate VSPI bus for XPT2046 resistive touch
│   ├── ui_screens.cpp/h      # MAIN, SETTINGS, WIFI_SCAN, EMERGENCY/FREEZE UI, LDR, night sleep, alarm
│   ├── ui_keyboard.cpp/h     # On-screen QWERTY keyboard
│   └── cyd_ota.cpp/h         # CYD Web Config (:80), chunked PROGMEM HTML, /update, ArduinoOTA
│
└── web_flasher/              # ESP Web Tools static flasher
    ├── index.html
    ├── manifests/*.json
    └── firmware/{main_controller,cyd_display}/firmware.bin
```

---

## 2. Build Environment & Flash Commands

- **Toolchain**: `arduino-cli` with `esp32:esp32` platform (`3.3.10` tested).
- **Mandatory FQBN**:
  `esp32:esp32:esp32:PartitionScheme=min_spiffs`
  *(Default partition scheme is too small for the ~1.32 MB binaries with OTA + LittleFS.)*
- **Always bump version constants & sync `web_flasher` before compiling a release**:
  - Update `FIRMWARE_VERSION` (`HTC_YYYYMMDDHHMM`) in [main_controller/config.h](file:///home/eki/Documents/Projects/HotTub/main_controller/config.h) and `CYD_FIRMWARE_VERSION` (`HTC_CYD_YYYYMMDDHHMM`) in [cyd_display/config.h](file:///home/eki/Documents/Projects/HotTub/cyd_display/config.h), along with the matching `"version"` in `web_flasher/manifests/*.json` and `web_flasher/firmware/*.bin`.

### Compile & Flash `main_controller`
```bash
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path /tmp/mc_build main_controller
cp /tmp/mc_build/main_controller.ino.bin web_flasher/firmware/main_controller/firmware.bin

# OTA flash (preferred when board is on WiFi):
python3 ~/.arduino15/packages/esp32/hardware/esp32/3.3.10/tools/espota.py \
  -i <CONTROLLER_IP> -p 3232 -f /tmp/mc_build/main_controller.ino.bin
```

### Compile & Flash `cyd_display`
```bash
# 2.8" Resistive (ESP32-2432S028R, default):
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path /tmp/cyd_build cyd_display
cp /tmp/cyd_build/cyd_display.ino.bin web_flasher/firmware/cyd_display/firmware.bin

# 3.2" Capacitive (ESP32-2432S032C):
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs \
  --build-property "compiler.cpp.extra_flags=-DBOARD_CYD_32_CAPACITIVE" \
  --build-path /tmp/cyd32_build cyd_display
cp /tmp/cyd32_build/cyd_display.ino.bin web_flasher/firmware/cyd_display_32c/firmware.bin

# ESP32-S3 2.8" Capacitive (FBBA0125-002 / ES3C28P):
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=min_spiffs,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc \
  --build-property "compiler.cpp.extra_flags=-DBOARD_CYD_S3_28C -DUSER_SETUP_LOADED=1 -DILI9341_DRIVER=1 -DTFT_MISO=13 -DTFT_MOSI=11 -DTFT_SCLK=12 -DTFT_CS=10 -DTFT_DC=46 -DTFT_RST=-1 -DLOAD_GLCD=1 -DLOAD_FONT2=1 -DLOAD_FONT4=1 -DSMOOTH_FONT=1 -DSPI_FREQUENCY=40000000" \
  --build-path /tmp/cyds3_build cyd_display
cp /tmp/cyds3_build/cyd_display.ino.bin web_flasher/firmware/cyd_display_s3_28c/firmware.bin

# USB flash:
arduino-cli upload --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs -p /dev/ttyUSB0 --input-dir /tmp/cyd32_build cyd_display
```

### Reading CYD Serial Without Resetting
On Linux, opening `/dev/ttyUSB0` with `HUPCL` set pulses DTR/RTS and reboots the ESP32. To attach without resetting:
```bash
stty -F /dev/ttyUSB0 115200 -hupcl raw -echo && timeout 5 cat /dev/ttyUSB0
```

---

## 3. Critical Engineering Invariants & Pitfalls

### A. `ESPAsyncWebServer` / `AsyncTCP` Stability (Both Targets)
Several real-world HTTP hangs (`ping` alive with 100 ms jitter while port 80 timed out) were traced to `AsyncTCP` + WiFi modem sleep + heap churn:
1. **Disable WiFi Modem Sleep**: Always call `WiFi.setSleep(false)` and `WiFi.setAutoReconnect(true)` when configuring STA mode (`network.cpp`, `transport.cpp`).
2. **Close Keep-Alive Sockets**: Both `web_server.cpp` and `cyd_ota.cpp` set:
   ```cpp
   DefaultHeaders::Instance().addHeader("Connection", "close");
   ```
   to prevent browsers/clients from exhausting `AsyncTCP`'s socket pool.
3. **Zero-Copy `PROGMEM` Responses**: Never use `beginResponseStream` or `FPSTR` for large HTML pages (`> 4 KB`). Use `req->beginChunkedResponse("text/html", ...)` with `memcpy_P(...)` directly from `PROGMEM`.
4. **Safe WebSocket Broadcasts (`main_controller/web_server.cpp`)**: Never call `s_ws.textAll()`. Use `wsSafeBroadcast()`, which iterates `s_ws.getClients()`, checks `c.canSend()`, closes backed-up clients (`c.queueIsFull()` → `c.close(1008, "Slow client")`), and calls `s_ws.cleanupClients(2)`. Note: in `ESPAsyncWebServer 3.12.1`, `getClients()` yields `AsyncWebSocketClient` **references** (`.` not `->`).
5. **Never Touch SPI/TFT or Reconfigure WiFi Inside `AsyncTCP` Callbacks**:
   In `cyd_ota.cpp`, `/api/config` `POST` sets `s_pendingReapply = true` and `s_pendingReapplyMs = millis()`, sends `200 "Saved"` immediately, and lets `cydOtaUpdate()` in `loopTask` run `uiApplyRotationAndBrightness()`, `uiDrawCurrentScreen()`, and `transportReconfigure()` 150 ms later. Running them inside `AsyncTCP` caused SPI contention with `loop()` and tore down WiFi before the HTTP reply finished.
6. **Feed TWDT During `ArduinoOTA`**: Both `ota.cpp` and `cyd_ota.cpp` call `esp_task_wdt_reset()` inside `ArduinoOTA.onProgress(...)` so slow flash writes do not trip the 10 s task watchdog.

### B. CYD Non-Blocking Architecture (`cyd_display`)
1. **Core 0 HTTP Worker Task (`transport.cpp`)**:
   `HTTPClient::GET()`/`POST()` with `1500 ms` timeouts must **never** run on `loopTask`, or touch responsiveness drops to multi-second intervals. `httpWorkerTask` runs on Core 0, drains `s_httpCmdQueue` (size 8), polls `/api/status` every `CYD_HTTP_POLL_MS` (2000 ms), and pushes parsed `TubStatus` via `xQueueOverwrite(s_httpStatusQueue, &st)`.
2. **Silent WiFi Hang Recovery (`transport.cpp`)**:
   On the CYD, `WiFi.status()` can stay `WL_CONNECTED` even after the RF link goes silent (`HTTPClient` returning `-1` and `ping` failing). `httpWorkerTask` counts consecutive GET failures; at `>= 5` failures, it sets `s_forceWifiReconnect = true`, causing `transportUpdate()` to execute `WiFi.disconnect(false)` + `WiFi.begin(...)`. `WiFi.setTxPower(WIFI_POWER_15dBm)` is also set to prevent PA brownout/RF lockups on USB power.
3. **TFT Backlight PWM (`ui_screens.cpp`)**:
   `ledcAttach(PIN_TFT_BL, 5000, 8)` **must** be called **after** `tft.init()`. Calling it before allows `TFT_eSPI` to overwrite the GPIO 21 pin matrix, breaking `Bright -` / `Bright +` and LDR auto-brightness.
4. **Separate SPI Buses**:
   `TFT_eSPI` uses `HSPI`; `touch_xpt2046.cpp` uses a dedicated `SPIClass s_touchSpi(VSPI)` (CLK=25, MISO=39, MOSI=32, CS=33, IRQ=36). Do not merge them.
5. **Static/Dynamic Screen Splits**:
   `drawMainScreen()` and `drawEmergencyScreen()` cache `s_mainStaticDrawn` / `s_emergStaticDrawn` and only redraw dynamic text/pills on 1 s ticks. Never call `tft.fillScreen()` inside the 1 s refresh loop.
6. **Non-Blocking Audio Alarm**:
   Emergency/Freeze beeps in `uiUpdate()` use a `millis()` state machine (`s_alarmBeepPhase`, 2200 Hz / 1800 Hz every 4000 ms) — never `delay()`.

### C. Safety & Protocol Sync (`main_controller` ↔ `cyd_display`)
- **`FaultMask` bits** in [main_controller/types.h](file:///home/eki/Documents/Projects/HotTub/main_controller/types.h#L56-L64) (`0x0001`..`0x0020`) **must stay identical** to `faultMaskToStr()` in [cyd_display/transport.cpp](file:///home/eki/Documents/Projects/HotTub/cyd_display/transport.cpp).
- **`EspNowStatusPacket` / `EspNowCmdPacket` / `EspNowAckPacket`** (`#pragma pack(push, 1)`, `ESPNOW_MAGIC 0x4854`, `ESPNOW_PROTO_VER 1`) must match between `main_controller/espnow_bridge.h` and `cyd_display/types.h`.
- **Hardware Safety Rules** (`main_controller/relays.cpp`, `heater_fsm.cpp`, `safety.cpp`):
  - Never switch Pump 1 directly between `LOW` and `HIGH` without `PUMP1_DEADTIME_MS` (200 ms) off-time.
  - Heater relays (`L1`/`L2`) require `Pump 1` running, `HEATER_PRE_PURGE_MS` (10 s) satisfied, no active `FaultMask`, and `!heaterDisabled`.
  - Critical faults (`WATER_OVERHEAT`, `OUTLET_HILIMIT`, `LOW_FLOW_DELTA`) are latched in NVS (`cfg.latchedFaults`) across reboots and require explicit `clearfault` once safe.
  - `freezing` (`<= 4.0°C`) is **not** a lockout: Pump 1 and Heater stay active until `>= 8.0°C`.
  - **Periodic Purges** (`scheduler.cpp`): `updatePumpPoll()` runs Pump 1 `LOW_SPEED` for `PUMP_POLL_DURATION_MS` (30 s) after `PUMP_POLL_INTERVAL_MS` (30 min) idle, and runs Pump 2 / Pump 3 for `PUMP23_POLL_DURATION_MS` (15 s) after `PUMP23_POLL_INTERVAL_MS` (60 min) idle, staggered (`blockedByOther`) to prevent simultaneous motor inrush.
- **History & Weather Task (`history_weather.cpp`)**:
  - `weatherWorkerTask` runs on Core 0 (`8192` byte stack) using `WiFiClientSecure` (`setInsecure()`) to geocode `weatherLocation` (`api.zippopotam.us/ca/<FSA>` or `geocoding-api.open-meteo.com`) and poll `api.open-meteo.com` every 15 minutes. Never call `storageSaveConfig()` or `logMessage()` from Core 0; pass results via `s_weatherMux` to `historyWeatherUpdate()` on `loopTask`.
  - `/history.bin` (`HISTORY_FILE_MAGIC = 0x48544833` `"HTH3"`) stores 192 `HistoryPoint` structs (`epochSec`, `waterTempX10`, `airTempX10`, `tou`, `powerWatts`).
- **Power Metering (`power_meter.cpp`, `pins.h`)**:
  - `PIN_CT_L1` (`GPIO 34`) and `PIN_CT_L2` (`GPIO 35`) are on `ADC1` (safe with WiFi active). In `PowerMode::MEASURED_CT`, `measureCtRmsAmps()` samples 34 points over `16.66 ms` (1 full 60 Hz cycle) with a `6.0 mV` noise-floor clamp.

---

## 4. Simulating & Testing Emergencies on a Bench Controller

The Main Controller exposes `protocolExecuteCommand()` over `POST /serial` (with JSON `{"command":"..."}`) for safe bench testing without heating real water:

```bash
# 1. Trigger WATER_OVERHEAT (> 44.0°C)
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simtemp 45.5 46.0"}'

# 2. Trigger OUTLET_HILIMIT (> 48.0°C)
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simtemp 35.0 49.0"}'

# 3. Trigger SENSOR1_FAULT / SENSOR2_FAULT / both
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simfault 1"}'

# 4. Trigger FREEZING (<= 4.0°C)
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simtemp 2.0 2.0"}'

# 5. Return to normal (turn off simulation first, then clear latched fault)
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simfault off"}'
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"simtemp off"}'
curl -sS -X POST http://<IP>/serial -H "Content-Type: application/json" -d '{"command":"clearfault"}'
```
