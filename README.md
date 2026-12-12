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

### CYD Display (`ESP32-2432S028R`, `ESP32-2432S032C`, & `ESP32-S3 FBBA0125-002`)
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

## Documentation Index

- **[User Manual](file:///home/eki/Documents/Projects/HotTub/USER_MANUAL.md)** — Operation, CYD touchscreen guide, Web UI settings, schedules, emergency handling, and troubleshooting.
- **[AI Agent Architecture & Maintenance Guide](file:///home/eki/Documents/Projects/HotTub/AI_AGENT_GUIDE.md)** — Codebase architecture, FreeRTOS/SPI/AsyncTCP invariants, build/flash workflows, and simulation testing.
- **[Legacy / Reference Docs](file:///home/eki/Documents/Projects/HotTub/documents/README.md)** — Initial specifications and function reference.

---

## Hardware GPIO Connections

### Main Controller (`ESP32-WROOM-32` — [pins.h](file:///home/eki/Documents/Projects/HotTub/main_controller/pins.h))

| GPIO | Direction | Function | Notes |
| --- | --- | --- | --- |
| `13` | Output | Pump 1 Low Speed Relay | Active HIGH (Orange); 200 ms deadtime before High |
| `12` | Output | Pump 1 High Speed Relay | Active HIGH (Red); strapping pin (do not pull HIGH at boot) |
| `14` | Output | Pump 2 Relay | Active HIGH (Green) |
| `27` | Output | Pump 3 / Blower Relay | Active HIGH (Purple) |
| `25` | Output | Spa Light Relay | Active HIGH (Brown) |
| `32` | Output | Heater L1 Relay | Active HIGH (Blue); interlocked with Pump 1 |
| `33` | Output | Heater L2 Relay | Active HIGH (Yellow); interlocked with Pump 1 |
| `2` | Output | Piezo Speaker / Buzzer+ | Speaker− to GND; strapping pin (do not pull HIGH at boot) |
| `36` | Input (ADC1) | Water Temp Sensor 1 (NTC) | Inlet probe (`VP / ADC1_CH0`) |
| `39` | Input (ADC1) | Outlet Temp Sensor 2 (NTC) | Heater tube probe (`VN / ADC1_CH3`) |
| `34` | Input (ADC1) | Optional CT Clamp L1 | Split-core CT + `1.65V` bias (`ADC1_CH6`) |
| `35` | Input (ADC1) | Optional CT Clamp L2 | Split-core CT + `1.65V` bias (`ADC1_CH7`) |
| `16` | Input (UART2) | Top Controller `UART2 RX` | `115200` baud wired link |
| `17` | Output (UART2) | Top Controller `UART2 TX` | `115200` baud wired link |

### CYD Display (`ESP32-2432S028R` / `ESP32-2432S032C` / `ESP32-S3 FBBA0125-002` — [config.h](file:///home/eki/Documents/Projects/HotTub/cyd_display/config.h) & [touch_xpt2046.cpp](file:///home/eki/Documents/Projects/HotTub/cyd_display/touch_xpt2046.cpp))

| GPIO | Function (`S028R` / `S032C` / `S3-28C`) | Notes |
| --- | --- | --- |
| `21` / `27` / `45` | TFT Backlight (`PWM`) | `ledcAttach` after `tft.init()` |
| `26` *(S028R/S032C)* | Onboard Speaker (LEDC) | Guarded with `#ifdef PIN_CYD_SPEAKER` (omitted on S3 N16R8) |
| `1, 4, 5, 7, 8` *(S3-28C)* | ES8311 I²S Audio + Amp | `Audio_EN=1 (LOW)`, `MCK=4`, `SCK=5`, `LRC=7`, `DO=8`, I²C `0x18` |
| `34` *(S028R/S032C)* | Onboard LDR Light Sensor | Guarded with `#ifdef PIN_CYD_LDR` (GPIO 34 is PSRAM on S3 N16R8) |
| `25, 39, 32, 33, 36` | `S028R` Touch (`XPT2046` VSPI) | `CLK=25, MISO=39, MOSI=32, CS=33, IRQ=36` |
| `33, 32, 25, 21` | `S032C` Touch (`GT911` I²C) | `SDA=33, SCL=32, RST=25, INT=21` (`bb_captouch`) |
| `16, 15, 18, 17` | `S3-28C` Touch (`FT6336` I²C) | `SDA=16, SCL=15, RST=18, INT=17` (`bb_captouch`) |
| `12, 13, 14, 15, 2` | `S028R`/`S032C` TFT (`HSPI`) | `MISO=12, MOSI=13, SCLK=14, CS=15, DC=2` (`ILI9341`/`ST7789`) |
| `13, 11, 12, 10, 46` | `S3-28C` TFT (`SPI`) | `MISO=13, MOSI=11, SCLK=12, CS=10, DC=46` (`ILI9341` + `invertDisplay(true)`) |

*(For the planned **Switch Top Controller** pinout, see [switch_top_controller/README.md](file:///home/eki/Documents/Projects/HotTub/switch_top_controller/README.md).)*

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
