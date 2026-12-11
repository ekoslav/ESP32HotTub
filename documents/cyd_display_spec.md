# Hot Tub CYD Display (`cyd_display/`) — Application Specification

> **Target Hardware:** `ESP32-2432S028` ("Cheap Yellow Display" — 2.8" 320×240 ILI9341 TFT + XPT2046 Resistive Touch, `ESP32-D0WD-V3`, 4 MB Flash, CH340 USB-UART, Bench MAC `04:83:08:40:F7:9C`).
>
> **Goal:** Replace the legacy CYD display firmware while preserving its familiar tub-side UI, adding 180° screen rotation, a full Settings/Control Panel, and selectable **Serial (Legacy)**, **ESP-NOW**, and **WiFi HTTP** links to `main_controller/`.

---

## 1. Hardware Pinout (`ESP32-2432S028`)
| Function | GPIO | Notes |
| :--- | :---: | :--- |
| TFT Display (ILI9341) | `MISO=12, MOSI=13, SCLK=14, CS=15, DC=2, RST=-1, BL=21` | Matches existing `TFT_eSPI/User_Setup.h` (`320×240` landscape) |
| Touch (XPT2046) | `TOUCH_CS=33` (+ SPI pins / IRQ `36` if used) | Calibrated per rotation (`1` = normal, `3` = 180° flipped) |
| Wired Main-Controller Link | `UART0` (`TX=1, RX=3`, 115200 8N1) | 4-pin JST connector next to USB (`VIN, TX, RX, GND`) → `main_controller` `UART2` (`GPIO 16/17`) |

---

## 2. UI Screens & Controls

### 2.1 Main Screen (Matches & Enhances `images/legacy.jpg`)
- **Top-Left Button (`↻` Rotate Icon):** Flips screen & touch orientation **180°** (`rotation 1 ↔ 3`) and persists setting so the display can be read from **inside** or **outside** the hot tub.
- **Top-Center:** `Water temperature` large readout (e.g. `36.5°C` or `FAULT` / `--.-°C` if disconnected) + compact **Heater / Eco / Fault** status pill (`IDLE`, `PRE_PURGE`, `HEATING`, `COOLDOWN`, `DISABLED`, `LOCKOUT`, `ECO`).
- **Top-Right Button (`⚙` Gear Icon):** Opens the **Settings & Control Panel** screen.
- **Middle:** `Target temperature` with `-` (`-0.5°C` / `-1.0°C`) and `+` (`+0.5°C` / `+1.0°C`) buttons + large local clock (`HH:MM` synced from `[STATUS]` `datetime` or NTP).
- **Bottom Row (4 Touch Buttons):**
  - `pump1` (shows `Off` / `Low` / `High`, cycles `OFF → LOW → HIGH → OFF` or `LOW ↔ HIGH` when heating)
  - `pump2` (active highlight when ON)
  - `pump3` (active highlight when ON)
  - `lights` (active highlight when ON)
- **Fault / Overheat Alert Bar:** Tapping a `LOCKOUT` / `FAULT` banner prompts to send `clearfault` (when safe).

### 2.2 Settings & Control Panel Screen (`⚙` Gear Icon)
- **Back (`←`)** button to return to Main Screen.
- **Transport Mode Selector:** `Serial (Wired)` | `ESP-NOW (Wireless)` | `WiFi HTTP`
- **Main Controller Actions:**
  - `Eco Mode` toggle (`ON` / `OFF`)
  - `Heater` toggle (`ENABLED` / `DISABLED`)
  - `Clear Fault` button
- **Connection Config (editable via on-screen touch UI or CYD Web UI):**
  - Target `Main Controller IP` (for WiFi HTTP mode, e.g. `192.168.6.131` / `.132`)
  - `Main Controller MAC` & `WiFi Channel` (for ESP-NOW mode)
  - `Screen Brightness` & `Auto-Dim` timer
  - `Rotate 180°` button
- **WiFi Provisioning via CYD WiFi Card (Available in Serial Mode):**
  - **WiFi Scan Screen:** Uses the CYD's own WiFi radio (`WiFi.scanNetworks()`) to list nearby 2.4 GHz SSIDs with signal strength (RSSI) and security indicator (paginated touch list + `Rescan` button).
  - **On-Screen Virtual Keyboard:** Tapping the **Password** field (or custom SSID / IP field) opens a responsive 320×240 touch **QWERTY virtual keyboard** (`abc` / `ABC` Shift, `123` symbols, `Space`, `Bksp`, `Show/Hide`, `Cancel`, `Connect`).
  - **Provision Main Controller Over Serial:** Sends `setwifiname <ssid>`, `setwifipassword <pwd>`, and `connectwifi` over `UART0` to `main_controller` (with option to also save the same WiFi credentials on the CYD itself).

---

## 3. Three Communication Modes to `main_controller/`

| Mode | Physical / Wireless Link | Telemetry In | Commands Out |
| :--- | :--- | :--- | :--- |
| **1. Serial (Legacy Wired)** | 4-pin JST (`VIN/TX/RX/GND`) ↔ `main_controller` `UART2` (`115200 8N1`) | Parses `[STATUS] {...}` JSON lines | Sends `settargettemperature`, `pump1 cycle`, `pump2 toggle`, `pump3 toggle`, `lights toggle`, `disableheater`, `ecomode`, `clearfault` |
| **2. ESP-NOW (Wireless)** | 2.4 GHz peer-to-peer (router-independent, auto-channel scan or fixed channel) | Receives `EspNowStatusPacket` (`< 64 B`) | Sends `EspNowCmdPacket` & receives `EspNowAckPacket` (register CYD MAC `04:83:08:40:F7:9C` on main controller via `espnowadd`) |
| **3. WiFi HTTP (LAN)** | WiFi STA (with SoftAP fallback config portal) | Polls `GET http://<ip>/api/status` every 2 s | Sends `POST http://<ip>/api/control` JSON & `POST /api/config` |

- **OTA & Web Flasher Support:**
  - When WiFi is enabled, the CYD also hosts `ArduinoOTA` (`HotTubCYD_<MAC4>.local`) and a lightweight config/OTA upload page (`POST /update`).
  - Export binaries (`bootloader.bin`, `partitions.bin`, `boot_app0.bin`, `firmware.bin`) to `../web_flasher/firmware/cyd_display/` and update `../web_flasher/manifests/cyd_display.json`.
