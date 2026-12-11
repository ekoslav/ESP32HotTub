# Hot Tub System — Portable Multi-Target Web Flasher (`./web_flasher`)

This folder provides a **portable, relative-path ESP Web Tools** installer for all ESP32 modules in the Hot Tub project so any board can be flashed initially from desktop Chrome or Edge over USB.

## Portability
- `index.html` references `./manifests/<target>.json` using relative paths.
- Each manifest in `manifests/` references `../firmware/<target>/*.bin` using relative paths.
- Copy or symlink this entire `web_flasher/` folder into any subfolder on an HTTPS server alongside other projects without editing any URLs.

## Supported Targets
| Target | Manifest | Firmware Folder |
| :--- | :--- | :--- |
| **Main Controller** (`main_controller`) | `./manifests/main_controller.json` | `./firmware/main_controller/` |
| **Top Controller** (`switch_top_controller`) | `./manifests/switch_top_controller.json` | `./firmware/switch_top_controller/` |
| **WiFi CYD Display** (`cyd_display`) | `./manifests/cyd_display.json` | `./firmware/cyd_display/` |

## Adding a New Module
1. Add `<target>.json` in `./manifests/` pointing to `../firmware/<target>/*.bin`.
2. Add an entry to `TARGETS` in `index.html`.
3. Place the compiled `bootloader.bin`, `partitions.bin`, `boot_app0.bin`, and `firmware.bin` inside `./firmware/<target>/`.

> **Note:** Chrome WebSerial requires **HTTPS** (or `http://localhost` for local testing).
