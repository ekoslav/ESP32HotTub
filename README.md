# HotTub — ESP32 Balboa EL2000 Replacement & CYD Remote Display

A modular, safety-first ESP32 hot tub control system replacing a Balboa EL2000 spa pack, paired with an **ESP32-2432S028R ("Cheap Yellow Display" / CYD)** 2.8" resistive touchscreen remote.

## System Components

| Component | Directory | Hardware | Purpose |
| --- | --- | --- | --- |
| **Main Controller** | [main_controller/](file:///home/eki/Documents/Projects/HotTub/main_controller) | ESP32-WROOM-32 | Relay control, dual NTC temperature sensing, safety lockouts, heater FSM, TOU/filter scheduler, Web UI, WebSocket, Syslog, ESP-NOW bridge, OTA |
| **CYD Remote Display** | [cyd_display/](file:///home/eki/Documents/Projects/HotTub/cyd_display) | ESP32-2432S028R (2.8" ILI9341 + XPT2046) | Local/wireless touchscreen UI, emergency & freeze alerts, audible alarm, LDR auto-brightness, night sleep, CYD Web Settings & OTA |
| **Web Flasher** | [web_flasher/](file:///home/eki/Documents/Projects/HotTub/web_flasher) | Browser (Web Serial / ESP Web Tools) | Zero-install USB flashing portal ([Live GitHub Pages Flasher](https://ekoslav.github.io/ESP32HotTub/web_flasher/)) |

## Key Features

- **Safety-First Heater FSM**: Dual NTC probes (Water Inlet + Heater Outlet) with 200 ms pump speed-change deadtime, 10 s pre-purge, 30 s cooldown, hardware-level interlocks, and latched safety lockouts (`WATER_OVERHEAT`, `OUTLET_HILIMIT`, `LOW_FLOW_DELTA`, `SENSOR1_FAULT`, `SENSOR2_FAULT`, `RELAY_INTERLOCK`).
- **Freeze Protection**: Automatic Pump 1 circulation and heating below `4.0°C` (auto-clears above `8.0°C`), with a dedicated CYD **Freeze Warning** screen.
- **3 CYD Transport Modes**:
  - **Serial (Wired)**: 115200 baud UART link (`[STATUS] <json>` + text commands).
  - **ESP-NOW (Wireless)**: Low-latency peer-to-peer binary protocol with auto channel scan (ch 1–13) and device/controller naming.
  - **WiFi HTTP**: Background FreeRTOS HTTP polling (`/api/status` & `/api/control`) with automatic WiFi recovery.
- **Time-of-Use (TOU) & Scheduling**: Eco temperature offset, scheduled filtration windows, periodic 30 s Pump 1 LOW temperature-sampling purge (every 30 min idle) and staggered 15 s Pump 2/3 line purges (every 60 min idle), NTP time sync with POSIX timezone rules, and LittleFS persistence.
- **48-Hour History & Outside Weather (`/graph`)**: 15-minute average water temp, live outside air temp (Open-Meteo + automatic postal/city geocoding, default `L6W 1R6`), pastel TOU rate background shading, and Power (`kW` / `48h kWh`) tracking.
- **Power Monitoring (Estimate or Measured CT)**: Software wattage estimation from relay states or true RMS split-core CT clamp measurement on `GPIO 34` / `GPIO 35`.
- **Full-Screen CYD Emergency & Freeze Alerts**: Auto-wakes backlight, shows plain-English diagnostics, and sounds a non-blocking piezo alarm with **Mute**, **Clear Fault**, and **Hide** controls.
- **Zero-Copy Async Web UI & OTA**: Chunked `PROGMEM` HTML serving, `Connection: close`, safe WebSocket broadcasting, mDNS (`HotTub_<MAC4>.local`, `HotTubCYD_<MAC4>.local`), ArduinoOTA, and Web `/update` `.bin` upload.

## Quick Build & Flash (`arduino-cli`)

Both sketches use the ESP32 `min_spiffs` partition scheme (`esp32:esp32:esp32:PartitionScheme=min_spiffs`) to leave room for OTA + LittleFS.

### Main Controller
```bash
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path /tmp/mc_build main_controller
cp /tmp/mc_build/main_controller.ino.bin web_flasher/firmware/main_controller/firmware.bin
# USB flash:
arduino-cli upload --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs -p /dev/ttyUSB0 --input-dir /tmp/mc_build main_controller
# Or OTA flash (replace IP):
python3 ~/.arduino15/packages/esp32/hardware/esp32/3.3.10/tools/espota.py -i 192.168.6.131 -p 3232 -f /tmp/mc_build/main_controller.ino.bin
```

### CYD Display
```bash
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path /tmp/cyd_build cyd_display
cp /tmp/cyd_build/cyd_display.ino.bin web_flasher/firmware/cyd_display/firmware.bin
# USB flash:
arduino-cli upload --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs -p /dev/ttyUSB0 --input-dir /tmp/cyd_build cyd_display
```

## Documentation Index

- **[User Manual](file:///home/eki/Documents/Projects/HotTub/USER_MANUAL.md)** — Operation, CYD touchscreen guide, Web UI settings, schedules, emergency handling, and troubleshooting.
- **[AI Agent Architecture & Maintenance Guide](file:///home/eki/Documents/Projects/HotTub/AI_AGENT_GUIDE.md)** — Codebase architecture, FreeRTOS/SPI/AsyncTCP invariants, build/flash workflows, and simulation testing.
- **[Legacy / Reference Docs](file:///home/eki/Documents/Projects/HotTub/documents/README.md)** — Initial specifications and function reference.

---

## Interface Renderings

### Main Controller Web UI

| Control (`/`) | 48-Hour Graph (`/graph`) |
| --- | --- |
| ![Main Controller Control](documents/images/web_control.png) | ![Main Controller Graph](documents/images/web_graph.png) |

| Configuration (`/settings`) | System & OTA (`/system`) |
| --- | --- |
| ![Main Controller Settings](documents/images/web_settings.png) | ![Main Controller System](documents/images/web_system.png) |

### CYD Touchscreen Display (`320×240`)

| Main Screen | Settings & Control |
| --- | --- |
| ![CYD Main Screen](documents/images/cyd_main.png) | ![CYD Settings Screen](documents/images/cyd_settings.png) |

| Emergency Lockout | Freeze Warning |
| --- | --- |
| ![CYD Emergency Screen](documents/images/cyd_emergency.png) | ![CYD Freeze Warning Screen](documents/images/cyd_freeze.png) |
