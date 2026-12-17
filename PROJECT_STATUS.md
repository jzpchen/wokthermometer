# Project Status & Phase Handoff: Wok Thermometer & Multi-Burner Stove Watch

*Last updated: 2026-12-16*

This document records the exact hardware, firmware, network, mechanical, and phase state of the project so any future session can pick up seamlessly.

---

## 1. Current Phase & Immediate Next Steps

| Phase | Description | Status |
| :--- | :--- | :--- |
| **Phase 1** | Bench bring-up (`ESP32-S3-Zero` + `1.3" SH1106` OLED + EC11 dial + passive buzzer), PlatformIO build, native unit tests (`3/3`), cross-VLAN HTTP Push OTA, and live Web Dashboard (`http://rangethermo.lan/`) | **COMPLETE** |
| **Phase 2** | Parametric 3D snap-fit clamshell enclosure (`cad/generate_case.py`, flat support-free front bezel, compact bottom-keyed `Ø9.3 × 11.3 mm` `MLX90640-BAB` snout, unobstructed `70 × 30 mm` perfboard drop-in, `16/16` 3D collision & `0.0000 mm³` closed-mate proof) — printed & assembled | **COMPLETE** |
| **Phase 3** | Soldered `MCP1700-3302E/TO` (`3.31 V` verified) + passives + `MLX90640ESF-BAB`, live `768/768`-pixel thermal streaming on `Wire1` (`GPIO1=SCL`, `GPIO2=SDA`), interrupt-driven `PSH` short/long press, and polished OLED UI | **COMPLETE** *(ready for kitchen mount & calibration)* |
| **Phase 4** | Multi-burner Stove Watch (`RF`/`RR`/`LF`/`LR` independent 90th-percentile tracking + `20 s` runaway grace delay + configurable timeout/thresholds), bilinear `-12°` stovetop roll deskew, OLED 2×2 burner grid & named alert banners, Web UI 4-burner aiming, and optional `ntfy.sh`/webhook phone push alerts (`4/4` native tests) | **COMPLETE** |

---

## 2. Confirmed Hardware & Pinout

### MCU, Display, Audio & Sensor Components
- **MCU**: Waveshare `ESP32-S3-Zero-N8R8`, mounted on right side of `70 × 30 mm` perfboard via `2.54 mm` pin headers, USB-C pointing **down**, `C3` ceramic Wi-Fi antenna at **top-right** (farthest from stainless range hood).
- **Display + Input**: `1.3" SH1106` (`128 × 64`) monochrome I2C OLED + EC11 rotary encoder (`64.90 × 35.03 × 1.60 mm` blue PCB). Wired with **7 pins** (onboard `CON` and `BAK` buttons left unwired; UI runs 100% on rotary twist + short/long `PSH`, with `Ø2.2 mm` faceplate pinholes over `BAK`/`CON` for future-proofing).
- **Buzzer**: Open-bottom **passive** 12 mm buzzer soldered on perfboard (`+` to `GPIO10`, `-` to `GND`). *(Future option: add NPN transistor `2N2222`/`S8050` driving from `5V` rail for ~2× louder Stove Watch siren).*
- **Thermal Sensor (In Transit from DigiKey)**:
  - `MLX90640ESF-BAB-000-SP` (`55° × 35°` tall barrel 32×24 LWIR array, TO-39 4-lead can, Qty 1).
  - `MCP1700-3302E/TO` (`3.30V ±0.4%`, `250 mA` TO-92 LDO, ceramic-cap stable, Qty 2 ordered).
  - Home parts bin passives: `C_in = 1 µF` (`MCP1700` `VIN`→`GND`), `C1 = 10 µF` + `C2 = 0.1 µF` (`MLX90640` `VDD`→`GND`), `R1 = R2 = 1 kΩ – 4.7 kΩ` I2C pull-ups (`SDA`/`SCL` → `ESP32` `3V3`).
  - Sensor mounts in the bottom-left enclosure snout via **4 short (`~6 cm`) flexible `28–30 AWG` silicone wires** from the left side of the perfboard.

### Exact `ESP32-S3-Zero-N8R8` Pin Assignment (`include/config.h`)

| `ESP32-S3-Zero` Pin | Connected To | Bus / Notes |
| :--- | :--- | :--- |
| `5V` | `MCP1700-3302E/TO` Pin 2 (`VIN`, center leg) | Feeds isolated `3.30V` sensor LDO (max `6.0V` input!) |
| `3V3` | OLED Pin 9 (`VCC`, square pad) + `R1`/`R2` pull-ups | Logic & OLED `3.3V` rail |
| `GND` | OLED Pin 8 (`GND`), `MCP1700` Pin 1 (left leg), `MLX90640` Pin 3, Buzzer `-` | Common ground |
| `GPIO1` | `MLX90640` Pin 4 (`SCL`) | **`Wire1`** Hardware I2C (`400 kHz`, `0x33`) |
| `GPIO2` | `MLX90640` Pin 1 (`SDA`) | **`Wire1`** Hardware I2C (`400 kHz`, `0x33`) |
| `GPIO3` | OLED Pin 2 (`SDA`) | **`Wire`** Hardware I2C (`400 kHz`, `0x3C`) |
| `GPIO4` | OLED Pin 3 (`SCL`) | **`Wire`** Hardware I2C (`400 kHz`, `0x3C`) |
| `GPIO5` | OLED Pin 5 (`TRA`) | EC11 Rotary Phase A (`INPUT_PULLUP`, 2 edges/detent) |
| `GPIO6` | OLED Pin 6 (`TRB`) | EC11 Rotary Phase B (`INPUT_PULLUP`) |
| `GPIO7` | OLED Pin 4 (`PSH`) | EC11 Push (`SHORT` press / `700 ms LONG` press) |
| `GPIO10` | Passive Buzzer `+` | PWM `tone()` chimes & resonant `2400↔2750 Hz` Stove Watch warble |
| `GPIO21` | Onboard `WS2812` RGB LED | Status LED (Blue=Wi-Fi, Cyan=Bench, Green=Ready, Amber=Hot, Purple=OTA, Red=Alarm) |

> **Pre-Flight Check Before Connecting `MLX90640`**:
> 1. Holding `MCP1700-3302E/TO` flat printed face toward you, legs down: **Left = `GND`**, **Center = `VIN (5V)`**, **Right = `VOUT (3.30V)`**.
> 2. Measure `VOUT` with a multimeter (`3.28V – 3.33V`) **before** connecting `MLX90640` (`3.6V` abs max!).
> 3. Verify TO-39 tab orientation against Melexis datasheet (Pin 1 = `SDA`, Pin 2 = `VDD`, Pin 3 = `GND`/case, Pin 4 = `SCL`) and orient sensor roll so the `32`-pixel (`55°`) wide axis spans **Left↔Right** across the cooktop.

---

## 3. Network, OTA & Web Endpoints

- **Device Wi-Fi**: Dedicated IoT VLAN with fixed DHCP + local DNS **`rangethermo.lan`** (credentials stored locally in git-ignored `include/secrets.h`).
- **Cross-VLAN OTA**: Uses single outbound `HTTP POST /ota` via `scripts/http_ota_upload.py` (`custom_ota_ip = rangethermo.lan` in `platformio.ini`, or override with `OTA_IP=<device-ip>`).
- **Live HTTP Endpoints**:
  - `GET  http://rangethermo.lan/` — Mobile/desktop dark-mode **Web Dashboard** (live color `32×24` Ironbow thermal canvas, click-to-center wok ROI, target/emissivity sliders, Demo Mode toggle, beep/siren test buttons).
  - `GET  http://rangethermo.lan/api/status` — Live JSON telemetry.
  - `GET  http://rangethermo.lan/api/frame` — `768`-pixel thermal frame in `°F`.
  - `POST http://rangethermo.lan/api/config` — Update `target`, `emiss`, `cx`, `cy`, `r`, `demo` (persisted to NVS `Preferences`).
  - `GET  http://rangethermo.lan/i2c` — Fast `0x3C`/`0x3D` OLED I2C bus check.
  - `GET  http://rangethermo.lan/beep` — 2-tone buzzer chirp test.
  - `GET  http://rangethermo.lan/alarm` *(optional `?hz=2700&ms=5000`)* & `/alarm/stop` — Stove Watch siren test.
  - `GET  http://rangethermo.lan/update` & `POST /ota` — Browser & CLI firmware OTA.

---

## 4. Kitchen Geometry & Multi-Burner Optical Aiming

Coordinate frame (origin `(0, 0, 0)` at enclosure mount on left side of right upper cabinet, `24"` above smooth glass-top electric range; `+X = Right`, `+Y = Back`, `+Z = Up`):

- **Burner Centers (inches from mount)**:
  - **Right-Front (Primary 12" Wok)**: `(-13.0", -6.0", -24.0")`
  - **Right-Rear**: `(-13.0", +4.0", -24.0")`
  - **Left-Front**: `(-25.0", -6.0", -24.0")`
  - **Left-Rear**: `(-25.0", +4.0", -24.0")`
- **Enclosure Snout Aim Vector**: **`(-18.0", -1.5", -24.0")`** (`unit = (-0.599, -0.050, -0.799)`):
  - Captures **all 4 burners** inside `MLX90640-BAB`'s `55° × 35°` (`32 × 24`) frame with `0°` roll:
    - Right-Front Wok lands at `px (20.6, 17.9)` (`~9°` off-axis, ~50–60 pixels across flat wok base, zero Fresnel emissivity error; `ε = 0.91` covers non-stick, seasoned carbon steel, and cooking oil within `±5–7°F`).
    - Right-Rear `px (20.2, 3.6)`, Left-Front `px (10.3, 16.6)`, Left-Rear `px (9.9, 5.2)`.

---

## 5. Exact Caliper Measurements & 3D Enclosure (`cad/generate_case.py`)

- **Toolchain**: Python 3.14 virtualenv `.venv-cad` (`manifold3d`, `trimesh`, `numpy`). Regenerate STLs anytime with:
  ```bash
  .venv-cad/bin/python cad/generate_case.py
  ```
- **Verified Caliper Dimensions**:
  - **Blue `1.3" SH1106` PCB**: `64.90 × 35.03 × 1.60 mm`; 4× M3 corner holes; real OLED screen edge = `33.00 × 19.03 mm` (`4.50 mm` left, `6.00 mm` top, `10.00 mm` bottom) with **`1.00 mm` bezel mask on all 4 sides → `31.00 × 17.03 mm` viewport** (`5.50 mm` left, `7.00 mm` top, `11.00 mm` bottom — hides glass edge imperfections and the lower wiring bar while exposing 100% of the `29.42 × 14.70 mm` active pixels; bottom FPC ribbon folds through the board's `3.0 mm` recessed notch); OLED glass top = **`1.70 mm`** above PCB; EC11 square metal base = **`4.40 mm`** above PCB; `BACK`/`CONFIRM` buttons = `2.50 mm`; black EC11 side clips = `2.00 mm`; SMDs = `1.50 mm`.
  - **Green `70 × 30 mm` Perfboard**: `65.0 × 25.0 mm` M2 hole centers (`2.5 mm` inset); `3.5 mm` tall cylindrical M2 standoffs for under-board wiring; tallest point is downward USB-C port at **`16.0 mm`** above perfboard top surface, centered **`19.0 mm`** from right perfboard edge.
- **Enclosure Features Verified in `generate_case.py` (v2.1 — Confirmed Fit + 1 mm Window Mask)**:
  - **100% Flat Support-Free Front Bezel** (`FRONT_THICK = 5.20 mm`, pre-oriented face-down on `Z = 0` build plate for zero-support printing): round turret removed; `0.60 mm` (3 layers) solid flat front skin covers the `14.2 × 14.4 mm` (`4.60 mm` deep) EC11 square pocket leaving only the `Ø8.4 mm` shaft hole (covered by the `Ø14 mm` knob); `31.00 × 17.03 mm` OLED viewport with `0.90 mm` rounded 45° chamfer + 4-sided light-shielding collar (`1.80 mm` glass clearance) + `3.00 mm` deep wiring/epoxy relief below `9.25 mm`; `Ø2.2 mm` future-proof pinholes over `BACK`/`CONFIRM`; internal `"TOP ▲"` marker; 4× 45° countersunk `M3` front through-holes.
  - **Generous PCB Seating Clearance** (`INNER_W = 73.5 mm`, `INNER_H = 38.5 mm`): continuous perimeter alignment lip (bottom ribbon dent removed; `71.00 × 36.00 mm` inner lip opening gives `+0.97 mm` vertical clearance around the `35.03 mm` PCB, verified against a `+0.50 mm` expanded PCB envelope) + enlarged `36.30 × 24.45 mm` OLED glass pocket and `14.2 × 14.4 mm` EC11 pocket.
  - Clamshell retention & perfboard access: 5 rounded snap-detent ridges + matching internal grooves (`0.0000 mm³` closed-mate interference) + bottom fingernail pry slot. The blue OLED PCB bolts directly to the front bezel with `4× M3 × 10 mm` screws + `M3` nuts behind the PCB; the rear shell has no blocking front pillars so the `70 × 30 mm` perfboard + `ESP32-S3-Zero` drops straight in (`0°` tilt) onto the 4 rear `Ø5.4 × 3.5 mm` M2 standoffs.
  - Cabinet mount: `15.0 × 3.2 mm` filleted vertical mounting plate flush with the **front-right edge (`Y = 0`)** with two `Ø3.4 mm` (`3 mm` screw) holes placed `10.0 mm` from the cabinet edge (`5.0 mm` from the right edge of the tab) to prevent wood splitting.
  - Sensor snout: Compact bottom-left angled holder (`Ø19.2 × 17.5 mm`, aimed at `(-18.0", -1.5", -24.0")`) matched to caliper-verified `MLX90640ESF-BAB` (`Ø9.3 × 11.3 mm` body = `10.5 mm` barrel + `0.8 mm` gold base + `0.8 × 0.8 mm` tab): `Ø9.7 mm` snug full-length barrel bore + `1.3 mm` wide keyway slot on the bottom/back (`+Y`) side of the snout bore (prints on the bottom floor of the bore for max precision and locks the TO-39 tab at `0°` roll so the `32`-px wide `55°` axis spans Left↔Right) → `Ø8.2 mm` front retaining lip → `45°` flared `Ø16.6 mm` grease/glare hood (`0.000 mm³` sensor clash and `0.000 mm³` `55° × 35°` FOV vignetting).

---

## 6. Quick Developer Commands

```bash
# Run host unit tests (thermal ROI 85-95th percentile + Stove Watch state machine)
pio test -e native

# Build & flash over USB-C
pio run -e usb -t upload

# Wireless Cross-VLAN HTTP Push OTA (override with OTA_IP=<device-ip>)
pio run -e ota -t upload

# Regenerate & run 11-part 3D collision + topological genus=8 + closed-mate CAD checks
.venv-cad/bin/python cad/generate_case.py
```
