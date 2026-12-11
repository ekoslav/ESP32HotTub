# Hot Tub Controller — Documentation Index

This folder holds the design specifications for rebuilding the **ESP32 Hot Tub Main Controller (`main_controller/`)** firmware from scratch, before implementation begins.

## Documents
1. **[application_description.md](./application_description.md)** — Complete system architecture, Balboa EL2000 GPIO pinout, control logic, Heater & Pump 1 state machines, safety interlocks (overheat, hi-limit, sensor fault, low-flow delta, freeze protection), configuration schema, Web UI/REST/WebSocket API, single-UART2 top-controller protocol (`UART0` reserved for USB), ESP-NOW wireless bridge for additional controllers, and OTA flows.
2. **[function_reference.md](./function_reference.md)** — Planned module layout, core data types (`enums`/`structs`), complete list of every function with signatures and responsibilities, and a traceability matrix mapping all legacy functions (`Original_code` + live `HTC_202505262130`) to the new modules.
3. **[cyd_display_spec.md](./cyd_display_spec.md)** — Specification for the `ESP32-2432S028` CYD display (`cyd_display/`): UI layout matching `images/legacy.jpg`, 180° screen rotation, Settings/Control Panel, and selectable **Serial (Wired)** / **ESP-NOW** / **WiFi HTTP** transports.

## Quick Review Checklist (Before Coding)
- [ ] Confirm all GPIO pins and relay polarity (`Active HIGH` vs `Active LOW`) in `application_description.md` Section 2.2.
- [ ] Confirm safety thresholds (Water Overheat `44°C`, Outlet Hi-Limit `48°C`, Low-Flow Delta `6°C`, Freeze Protect `<= 4°C` / clear `>= 8°C`) in Section 3.4.
- [ ] Confirm heating hysteresis (`target - 1.0°C` ON / `target - 0.5°C` OFF), 10 s pre-purge, 30 s cooldown, and 200 ms Pump 1 dead-time in Sections 3.2–3.3.
- [ ] Confirm the single-UART2 top-controller protocol (`UART0` USB only) and ESP-NOW packet/peer design for additional controllers in Sections 5.2–5.3.
- [ ] Confirm the module/function list in `function_reference.md` covers every required behavior (and flag anything to add or remove).

## Agent resume
Resume with -c (or command below): 
agy --conversation=5033c482-1fc8-4681-8382-8467eaf627a