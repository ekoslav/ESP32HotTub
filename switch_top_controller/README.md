# Switch Top Controller (`switch_top_controller`) — Design & Hardware Specification

An ESP32-based **water-resistant spa-side top controller** using physical **5-pin illuminated pushbutton switches** (and an optional sealed readout display). It reuses the exact same communication protocols as `cyd_display` to control `main_controller`.

> **Build target**: `esp32:esp32:esp32:PartitionScheme=min_spiffs`  
> **Web Flasher Manifest**: [switch_top_controller.json](file:///home/eki/Documents/Projects/HotTub/web_flasher/manifests/switch_top_controller.json)

---

## 1. Display Options & Recommendation (Wet / Spa-Side Environment)

Because the top controller sits directly beside hot, chlorinated/brominated water, steam, and outdoor temperature swings:

| Option | Moisture / Chemical Resistance | Sunlight & Steam Readability | Cold Weather | Burn-in Risk | Verdict |
| --- | --- | --- | --- | --- | --- |
| **4-Digit 7-Segment LED** (`TM1637` or `HT16K33`) | **Excellent** — solid epoxy/plastic, easy to conformal-coat/pot behind a flat polycarbonate window | **Excellent** — bright in direct sun & steam | **Excellent** (`-20°C` to `+70°C`) | None | **Recommended** for spa shell |
| **OLED** (`SSD1306` / `SH1106` / `SSD1309`) | **Moderate** — glass is sealable, but exposed COF/FPC flex ribbon corrodes fast unless potted | **Good** at night/shade; **Poor** in direct sun | **Excellent** (`-40°C` to `+70°C`) | **High** if left on 24/7 | Viable only if potted + auto screen-off |
| **No Display (Switch LEDs only)** | **Best** — zero display window to seal | N/A | **Best** | None | Good minimal fallback if CYD is nearby |
| **TFT / STN LCD** | **Poor** — polarizers/seals delaminate in steam | Moderate | Poor in freezing cold | None | **Not recommended** |

### Recommended Setup
- **Primary**: A **4-digit 7-Segment LED module** (`TM1637` 2-wire CLK/DIO, or `HT16K33` I²C) mounted behind a sealed clear acrylic/polycarbonate window, with the PCB conformal-coated or potted in electronics-grade silicone/urethane.
  - Normal: Displays water temp (`38.5`).
  - Adjusting setpoint: Briefly shows `S39.0` for 2 seconds, then returns to water temp.
  - Emergency / Freeze: Flashes `OH` (Water Overheat), `HI` (Outlet Hi-Limit), `FLOU` (Low Flow), `SEn1` / `SEn2` (Sensor Fault), `rLY` (Interlock), or `ICE` (Freeze Protection) alternating with water temp.
- **Indoor Companion**: Keep the **CYD Display** indoors for full touchscreen graphs, WiFi scan, schedules, and detailed text diagnostics.

---

## 2. 5-Pin Illuminated Switch Wiring

**Selected Switch Hardware**:
- **Type**: 22 mm Waterproof Metal Pushbutton, **Momentary Reset**, **White Circle LED**, **3–8V (5V/6V)** rated.
- **Pins (5 total)**:
  - **Switch contacts (3 pins)**: `COM` (Common), `NO` (Normally Open), `NC` (Normally Closed)
  - **Integrated LED (2 pins)**: `LED+` (Anode), `LED-` (Cathode)

### Switch Input Wiring
- **Standard wiring**:
  - `COM` → `GND`
  - `NO` → ESP32 GPIO (`INPUT_PULLUP`, active `LOW` when pressed)
  - `NC` → Leave unconnected *(or optionally wire to a second GPIO if you want broken-wire / stuck-switch detection)*
- **Noise & moisture hardening** (recommended near spa pumps):
  - Add an external `10 kΩ` pull-up to `3.3V` + `100 nF` capacitor from GPIO to `GND` for hardware RC debounce (alongside 30–50 ms software debounce).
  - Avoid `GPIO 34–39` if relying on internal pull-ups (those pins are input-only with **no** internal `INPUT_PULLUP`).
  - Avoid ESP32 boot-strapping pins (`GPIO 0, 2, 12, 15`) for switches or pull-ups that could interfere with boot.

### Integrated LED Output Wiring (`3–8V` White LED via N-MOSFETs)
Because these switches have a **3–8V (nominal 5V–6V)** white ring LED (`Vf ≈ 3.0V` + internal series resistor):
- **Do not drive directly from a 3.3V ESP32 GPIO** — at `3.3V`, a white LED sized for `5V` will be very dim or fail to light cleanly.
- **Recommended MOSFET driver (per LED channel)**:
  - `LED+` → **5V rail**
  - `LED-` → **Drain (D)** of a logic-level N-MOSFET (`2N7002`, `BSS138`, or `IRLML2502`)
  - **Source (S)** → `GND`
  - **Gate (G)** → ESP32 GPIO through a `220 Ω–1 kΩ` series resistor, plus a `100 kΩ` pull-down resistor from Gate to `GND` *(keeps LEDs off during ESP32 reset/boot)*
- **Why N-MOSFETs over a Darlington array (`ULN2003`)**: Near-zero voltage drop across `D–S` (unlike a ~0.9 V Darlington drop, preserving full `5V` brightness), negligible ESP32 GPIO current, and clean `ledc` PWM support for **dim vs. bright** states (e.g., dim white for `Pump 1 LOW`, full bright for `Pump 1 HIGH`).

---

## 3. Recommended Control Layout (7 Switches)

**7 switches** (`PUMP 1`, `PUMP 2`, `PUMP 3`, `LIGHT`, `UP`, `DOWN`, `ENTER`) gives dedicated one-touch spa controls plus clean 7-segment menu & emergency handling:

| # | Switch | Normal Mode | Menu / Emergency Mode | LED Behavior |
| --- | --- | --- | --- | --- |
| 1 | **PUMP 1** | Cycle `OFF → LOW → HIGH → OFF` | Same | Off = off, dim/slow blink = `LOW`, bright = `HIGH` |
| 2 | **PUMP 2** | Toggle `ON / OFF` | Same | Solid = `ON`, Off = `OFF` |
| 3 | **PUMP 3** | Toggle `ON / OFF` | Same | Solid = `ON`, Off = `OFF` |
| 4 | **LIGHT** | Toggle `ON / OFF` | Same | Solid = `ON`, Off = `OFF` |
| 5 | **UP** | `+0.5°C` target (hold to repeat) | Next menu item / increment value | Pulses on press; breathing when `HEATING` |
| 6 | **DOWN** | `-0.5°C` target (hold to repeat) | Prev menu item / decrement value | Pulses on press |
| 7 | **ENTER** | Short: show setpoint / status; Long (2 s): open menu (`ECO`, `HEAT`, `MODE`, `CLR`) | Short: select / **MUTE** alarm; Long (2 s): **CLEAR FAULT** | Solid in menu; flashes with all LEDs on `LOCKOUT` |

*(Confirmed: 3-pump hot tub → use all 7 switches.)*

---

## 4. Suggested ESP32-WROOM-32 GPIO Map (Zero Strapping Conflicts)

Using external `10 kΩ` pull-ups + `100 nF` debounce caps lets you put 4 switches on the input-only pins (`GPIO 34–39`), avoiding all ESP32 boot-strapping pins (`GPIO 0, 2, 12, 15`):

| Function | GPIO | Notes |
| --- | --- | --- |
| Switch 1 (`PUMP1`) | `GPIO 34` | Input-only — requires external `10 kΩ` pull-up + `100 nF` cap |
| Switch 2 (`PUMP2`) | `GPIO 35` | Input-only — requires external `10 kΩ` pull-up + `100 nF` cap |
| Switch 3 (`PUMP3`) | `GPIO 36` | Input-only — requires external `10 kΩ` pull-up + `100 nF` cap |
| Switch 4 (`LIGHT`) | `GPIO 39` | Input-only — requires external `10 kΩ` pull-up + `100 nF` cap |
| Switch 5 (`UP`) | `GPIO 13` | External `10 kΩ` pull-up + `100 nF` cap (or `INPUT_PULLUP`) |
| Switch 6 (`DOWN`) | `GPIO 14` | External `10 kΩ` pull-up + `100 nF` cap (or `INPUT_PULLUP`) |
| Switch 7 (`ENTER`) | `GPIO 27` | External `10 kΩ` pull-up + `100 nF` cap (or `INPUT_PULLUP`) |
| LED 1 (`PUMP1`) | `GPIO 18` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 2 (`PUMP2`) | `GPIO 19` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 3 (`PUMP3`) | `GPIO 21` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 4 (`LIGHT`) | `GPIO 22` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 5 (`UP` / Heat) | `GPIO 23` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 6 (`DOWN`) | `GPIO 25` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| LED 7 (`ENTER`) | `GPIO 26` | MOSFET Gate (`220 Ω–1 kΩ` series + `100 kΩ` pull-down) |
| 7-Seg Display (`TM1637`) | `GPIO 32` (CLK), `GPIO 33` (DIO) | Or `HT16K33` I²C |
| Piezo Buzzer (optional) | `GPIO 4` | `tone()` / `noTone()` |
| Wired Serial (`UART2`) | `GPIO 16` (RX), `GPIO 17` (TX) | Connects to `main_controller` `PIN_UART2_TX` (17) / `PIN_UART2_RX` (16) |

---

## 5. Communication Protocols (Compatible with `main_controller`)

`switch_top_controller` should reuse the exact protocols already implemented in `main_controller` and `cyd_display`:

1. **Serial (Wired — Recommended for Spa-Side Panel)**
   - `115200` baud over `UART2` (`GPIO 16/17` ↔ `main_controller` `GPIO 17/16`).
   - Receives `[STATUS] <json>` telemetry lines; sends plain text commands:
     - `settargettemperature <float>`
     - `pump1 cycle`
     - `pump2 toggle`
     - `pump3 toggle`
     - `light toggle`
     - `eco on|off`
     - `clearfault`
2. **ESP-NOW (Wireless)**
   - Shares `EspNowStatusPacket`, `EspNowCmdPacket`, and `EspNowAckPacket` (`ESPNOW_MAGIC = 0x4854`, `ESPNOW_PROTO_VER = 1`) from [main_controller/espnow_bridge.h](file:///home/eki/Documents/Projects/HotTub/main_controller/espnow_bridge.h) and [cyd_display/types.h](file:///home/eki/Documents/Projects/HotTub/cyd_display/types.h).
   - Sends `senderName` (e.g. `"TopPanel"`) so it appears in the Main Controller's Connected Peers list.
3. **WiFi HTTP (Optional)**
   - Same Core 0 background `HTTPClient` worker pattern as [cyd_display/transport.cpp](file:///home/eki/Documents/Projects/HotTub/cyd_display/transport.cpp) (`/api/status`, `/api/control`, `/api/config`, `/update` OTA).

---

## 6. Planned Firmware Module Layout

Mirror `cyd_display` for consistency and maintainability:

```text
switch_top_controller/
├── switch_top_controller.ino   # setup()/loop(), 10s TWDT watchdog
├── config.h                    # Pins, debounce ms, ESPNOW_MAGIC, firmware version
├── types.h                     # TransportMode, TopConfig, TubStatus, ESP-NOW packets
├── storage.cpp / .h            # LittleFS /top_config.json persistence
├── transport.cpp / .h          # Serial UART2 + ESP-NOW + optional Core 0 HTTP worker
├── switches.cpp / .h           # Debounced 5-pin switch scanning, long-press, LED patterns
├── display_7seg.cpp / .h       # TM1637 / HT16K33 readout + fault code flashing
└── top_ota.cpp / .h            # Optional WiFi web config & OTA (if WiFi/Serial+WiFi enabled)
```

---

## 7. Power Supply (12V Input Recommended)

Driving the top controller with **12V DC** from the spa pack is ideal because it minimizes voltage drop over the cable run to the spa shell:

- **Input Protection (`12V` rail)**:
  - Reverse-polarity **Schottky diode** (e.g. `SS34`) + **`15V–18V` TVS diode** (`SMBJ15A`) + `100 µF` input capacitor to absorb inductive spikes when spa pumps/relays switch.
- **`12V → 5V` Switching Buck Converter** (e.g. `MP1584`, `TPS562201`, or `TRACO TSR 1-2450`):
  - **Do NOT feed 12V into an ESP32 `VIN` linear regulator (`AMS1117`) or `7805`**, as linear regulators dissipate too much heat (`>2 W` during WiFi/ESP-NOW bursts) inside a sealed enclosure.
  - The regulated **5V output** cleanly powers:
    1. ESP32 `5V / VIN` pin (so the onboard `3.3V` LDO stays cool).
    2. All **3–8V (5V/6V) switch LEDs** via the low-side N-MOSFETs (do **not** connect `3–8V` LEDs directly to `12V`).
    3. The **7-segment display** (`TM1637` / `HT16K33`).

---

## 8. Waterproofing Checklist

- **Switches**: Use **IP67/IP68 stainless or sealed momentary switches** with O-ring panel gaskets; seal rear switch solder lugs with **adhesive-lined marine heat-shrink** (or liquid electrical tape *only* on wire/switch lugs, not the PCB).
- **Display Window**: Mount the 7-segment display behind a **2–3 mm clear polycarbonate window** sealed with **neutral-cure** RTV silicone *(never acetic-cure/vinegar-smelling bathroom silicone, which corrodes copper traces)*.
- **PCB Coating (Use Electronics Conformal Coating — NOT Spray Rubber or Liquid Tape on the PCB)**:
  - **Recommended**: 2 thin coats of **silicone conformal coating** (e.g. *MG Chemicals 422B/422C*) or acrylic conformal coating (*419D*), masking USB/programming headers and the 7-segment face first. It is dielectric, thin enough not to trap heat on the `12V → 5V` buck converter/ESP32, non-corrosive, and repairable.
  - **Avoid on PCBs**:
    - *Liquid electrical tape* on the whole PCB (solvents can attack plastics/capacitors, traps heat, and is very hard to rework).
    - *Spray-on rubber* (*Plasti Dip* / *Flex Seal*) — too thick thermally, and can peel from solder mask in steam, trapping moisture underneath.
- **Enclosure**: Add a **gore-tex / ePTFE breather vent** or silica-gel desiccant packet inside the enclosure to prevent condensation during hot/cold cycles.
- **Cabling**: Keep `main_controller` ↔ `switch_top_controller` wiring low-voltage (`12V` power + `3.3V` UART2) with strain-relieved IP68 cable glands.
