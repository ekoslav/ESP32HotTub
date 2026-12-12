# HotTub System — User Manual

## 1. Overview

Your hot tub system consists of:
1. **Main Controller** (`HotTub_<MAC4>`): Mounted in the spa pack. Controls pumps, heater relays, spa light, sensors, schedules, and hosts the main web interface.
2. **CYD Touchscreen Display** (`HotTubCYD_<MAC4>`): 2.8" color touchscreen remote that connects to the Main Controller via **WiFi HTTP**, **ESP-NOW (Wireless)**, or **Serial (Wired)**, and also hosts its own web settings page.

---

## 2. Main Controller Web Interface

Open a browser to the Main Controller's IP address (for example `http://192.168.6.131` or `http://HotTub_<MAC4>.local`).

### First-Time WiFi Setup (Captive Portal)
If the Main Controller cannot connect to your saved WiFi within 30 seconds, it starts a temporary Access Point:
- **SSID**: `HotTub_<MAC4>` (e.g. `HotTub_0930`)
- **Password**: `admin1234`
- Connect with your phone/laptop and open `http://192.168.4.1`, go to **Settings**, enter your WiFi SSID/Password, and click **Save** (a confirmation modal pops up).

### Control Page (`/`)
- **Temperature & Telemetry Cards**: Shows Water Temp, Outlet Temp, Sensor Delta (`ΔT`), Effective Target, **Outside Air Temp** (from your configured location), **Power (`Est` / `CT` Watts)**, and Heater State (`IDLE`, `PRE_PURGE`, `HEATING`, `COOLDOWN`, `DISABLED`, `LOCKOUT`).
- **Periodic Circulation & Line Purges**: Whenever Pump 1 has been off for 30 minutes (e.g., during Eco setback), Pump 1 LOW automatically runs for **30 seconds** to sample fresh tub water. Additionally, Pump 2 and Pump 3 each cycle for **15 seconds** after 60 minutes of idle time (staggered so they never start simultaneously).
- **Target Temperature**: Adjust between `10.0°C` and `41.0°C` using `-0.5°C` / `+0.5°C` or direct setpoint controls.
- **Equipment Controls**:
  - **Pump 1**: Cycles `OFF` → `LOW` → `HIGH`.
  - **Pump 2**, **Pump 3**, **Lights**: Toggle `ON` / `OFF`.
  - **Eco Mode** & **Heater Enable/Disable**: Quick toggles.
- **Emergency & Freeze Banners**:
  - Red **Fault Banner**: Shows active fault name and a **Clear Fault** button.
  - Blue **Freeze Banner**: Shown automatically when water drops to `≤ 4.0°C` (Pump 1 + Heater run automatically until `8.0°C`).

### Graph Page (`/graph`)
- **48-Hour History**: Plots 15-minute averages for the last 48 hours (persisted to flash so history survives reboots).
- **Series**: **Water Temp (°C)** (cyan), **Outside Air Temp (°C)** (amber), and **Power (kW)** (purple, right-hand axis), plus **Now / Min / Max** and **48h kWh** summary cards.
- **TOU Rate Shading**: Background is shaded in pastel colors matching the active electricity rate (**green** = Low/Off-Peak, **orange** = Mid-Peak, **red** = High/On-Peak).
- **Interactive Inspection**: Hover or tap anywhere on the chart to see the exact time, rate period, water temp, air temp, and power.

### Settings Page (`/settings`)
- **Device Identity**: Custom Device Name (displayed on the CYD header and peers list).
- **WiFi & Network**: SSID, Password (leave blank to keep existing), Static/DHCP info.
- **Time & Location**: IANA timezone (default `America/Toronto`) with automatic NTP sync, plus **Location** (postal code or city, default `L6W 1R6`, Brampton, ON) with automatic Latitude/Longitude lookup for outside air temperature.
- **Electricity & Power Monitoring**:
  - **Estimate Mode**: Calculates power from active relay states using your configured wattages (Heater, Pump 1 Low/High, Pump 2, Pump 3, Light, Idle).
  - **Measured Mode**: Reads optional split-core CT clamps on `GPIO 34` (`L1`) and `GPIO 35` (`L2`) using configurable `CT Amps/Volt` (default `50 A/V` for `SCT-013-050`) and `Line Voltage per Leg` (default `120 V`).
- **Eco / TOU Schedule**:
  - Eco temperature offset (e.g. `-3.0°C`).
  - **Peak / Mid-Peak / Off-Peak** custom time windows (prepopulated with defaults) so heating shifts to off-peak hours.
- **Filter Windows**: Up to 3 daily filtration schedules (start time + duration).
- **Sensor Calibration**: Offset adjustments (`-10.0°C` to `+10.0°C`) for Sensor 1 (Water) and Sensor 2 (Outlet).
- Clicking **Save** displays a confirmation modal (`Saved` / error).

### System Page (`/system`)
- **Connected Peers**: Shows wireless ESP-NOW controllers/displays connected to the Main Controller (with display name, MAC, RSSI, and last-seen time).
- **System Logs**: Live ring-buffer logs (also streamable to a Syslog server).
- **Serial Console**: Run diagnostic/simulation commands directly from the browser.
- **Firmware OTA Update**: Upload a `.bin` firmware file via `/update` or trigger HTTP OTA pull.

---

## 3. CYD Touchscreen Display

### Main Screen
- **Header**:
  - Top-left **Rotate** button: Flips screen orientation `180°`.
  - Center title: Shows the connected Main Controller's **Device Name** (in WiFi/ESP-NOW mode) or `"Water temperature"`.
  - Top-right **Gear** icon: Opens **Settings & Control**.
- **Center**:
  - Large **Water Temperature** (`°C`) — turns **red** on overheat and **cyan** during freeze protection.
  - **Status Pill**: Shows Heater State (`HEATING`, `IDLE`, `ECO`, etc.) or `FLT: <FAULT>` in red. Tapping a red `FLT:` pill opens the Emergency screen.
  - **Target Temperature**: `-` and `+` buttons adjust target temperature in `0.5°C` steps.
- **Status Row**:
  - **Clock** (`HH:MM`), **IP address** (in WiFi HTTP mode, left of signal bars), **Signal strength bars** (WiFi or ESP-NOW RSSI), and **Sun / Moon icon** (indicates Day vs. Night schedule and whether Night Backlight Sleep is enabled).
- **Bottom Control Buttons**: `PUMP1`, `PUMP2`, `PUMP3`, `LIGHT`.

### Settings & Control Screen (on CYD)
- **BACK** (top-left): Return to Main screen.
- **Vol: Mute / 1 / 2 / 3 / 4 / Max** (top-right): Cycles speaker volume across 6 levels (`Mute` to `Max`, saved to flash).
- **Mode**: Cycles transport between `Serial (Wired)`, `ESP-NOW (Wireless)`, and `WiFi HTTP`.
- **Night: ON/OFF `<timeout>s`**: Toggles Night Backlight Sleep. When enabled, during Night hours (`nightStart` to `dayStart`), the backlight turns off after the timeout until the screen is touched (or an emergency wakes it).
- **Eco / Heat / Clear Flt**: Remote toggles for Eco mode, Heater Enable/Disable, and Fault Clear.
- **Scan WiFi**: Scans 2.4 GHz networks and opens an on-screen keyboard to enter the WiFi password.
- **IP: `<controllerIp>`**: Opens the on-screen keyboard to set the Main Controller IP.
- **Bright - / Auto / Bright +**:
  - Tap **Bright -** / **Bright +** to step manual brightness (`12` to `255` PWM).
  - Tap the middle **Auto** button to toggle **LDR Auto-Brightness**, which uses the CYD's onboard light sensor to dim in dark rooms and brighten in daylight.

### CYD Web Configuration Page
Open `http://<CYD_IP>` or `http://HotTubCYD_<MAC4>.local` in a browser to configure all CYD settings in one place:
- **Display Name** (shown on the Main Controller's peer list)
- **Transport Mode**, **Main Controller IP**, **Main Controller MAC**, **ESP-NOW Channel (1–13)**
- **WiFi SSID & Password**
- **Manual Brightness (10–255)** & **Auto Brightness (LDR)**
- **Night Backlight Sleep**, **Night Sleep Timeout (10–600 s)**, **Night Start Time**, **Day Start Time**
- **Emergency Audio Alarm** checkbox
- **Rotate Screen 180°**
- **Firmware OTA Update** (upload `.bin` directly to the CYD)

---

## 4. Emergency & Freeze Warnings

### Fault Lockout (`! EMERGENCY !` — Red Screen)
Triggered automatically when the Main Controller reports a safety fault:
- **`WATER_OVERHEAT`** (`> 44.0°C`): Heater locked out; Pump 1 runs to cool water. Clears once water drops below `42.0°C`.
- **`OUTLET_HILIMIT`** (`> 48.0°C`): Heater outlet too hot. Check circulation/valves. Clears below `44.0°C`.
- **`LOW_FLOW_DELTA`** (`ΔT > 6.0°C` for `> 5 s` while heating): Poor water flow through heater. Check filter/airlocks.
- **`SENSOR1_FAULT` / `SENSOR2_FAULT`**: Temperature probe disconnected, shorted, or out of range (`-10°C` to `85°C`).
- **`RELAY_INTERLOCK`**: Unexpected heater relay state detected.

**On the CYD Emergency Screen:**
- The screen **wakes from night sleep** automatically and plays a two-tone alarm every 4 seconds (if Audio Alarm is enabled).
- **MUTE ALARM**: Silences the CYD speaker for the current fault (automatically un-mutes if a *new* fault occurs).
- **CLEAR FLT**: Sends a clear-fault command to the Main Controller (succeeds only when temperatures/sensors are back in safe range).
- **HIDE**: Returns to the Main screen while keeping the red `FLT:` pill visible (tap the pill to reopen).

### Freeze Protection (`! FREEZE WARNING !` — Cyan/Blue Screen)
Triggered automatically when water drops to `≤ 4.0°C`:
- **Pump 1 and Heater remain active** (not locked out) to protect plumbing until water reaches `≥ 8.0°C`.
- Shows **MUTE ALARM** and **HIDE**, and automatically exits back to the Main screen once water warms above `8.0°C`.

---

## 5. USB Web Flasher

If you need to flash a blank or unbootable ESP32 over USB without installing Arduino tools:
1. Open the live Web Flasher at **https://ekoslav.github.io/ESP32HotTub/web_flasher/** (or local [web_flasher/index.html](file:///home/eki/Documents/Projects/HotTub/web_flasher/index.html)) in Chrome or Edge.
2. Select **Main Controller** or **CYD Display**, click **Connect**, choose `/dev/ttyUSB0` (or COM port), and flash.
