# Wok Thermometer & Stove Watch (`ESP32-S3-Zero` + `MLX90640-BAB`)

Hands-free infrared wok temperature monitor (200°F–500°F) and unattended-burner **Stove Watch** for a smooth glass-top electric range, mounted on the right upper cabinet corner (`25"` high, `13"` right of burner center, `6"` back from front burner).

## Hardware Pinout (`ESP32-S3-Zero-N8R8`)

| ESP32-S3 Pin | Connects To | Function |
| :--- | :--- | :--- |
| `5V` | `MCP1700-3302E/TO` Pin 2 (`VIN`) + Future `5V` Buzzer Driver | 5V USB rail |
| `3V3` | OLED Pin 9 (`VCC`) + `R1`/`R2` (`1k–4.7k`) pull-ups | Logic & OLED 3.3V |
| `GND` | OLED Pin 8 (`GND`), `MCP1700` Pin 1, `MLX90640` Pin 3, Buzzer `-` | Common ground |
| `GPIO1` | `MLX90640` Pin 4 (`SCL`) | `Wire1` SCL (`400 kHz`) |
| `GPIO2` | `MLX90640` Pin 1 (`SDA`) | `Wire1` SDA (`400 kHz`) |
| `GPIO3` | OLED Pin 2 (`SDA`) | `Wire` SDA (`400 kHz` HW I2C) |
| `GPIO4` | OLED Pin 3 (`SCL`) | `Wire` SCL (`400 kHz` HW I2C) |
| `GPIO5` | OLED Pin 5 (`TRA`) | EC11 Rotary A |
| `GPIO6` | OLED Pin 6 (`TRB`) | EC11 Rotary B |
| `GPIO7` | OLED Pin 4 (`PSH`) | EC11 Push (Short: Demo/Next/Mute; Hold 0.7s: Menu/Save) |
| `GPIO10` | Passive Buzzer `+` (direct for v1; `5V` NPN driver optional) | PWM Chime & Stove Watch Siren |
| `GPIO21` | Onboard `WS2812` RGB LED | Diagnostic Status LED |

*(Setup: copy [include/secrets.example.h](include/secrets.example.h) to `include/secrets.h` with your Wi-Fi credentials.)*

## Onboard Status LED (`GPIO21`)
- **Blue blink**: Connecting to Wi-Fi
- **Cyan pulse**: Wi-Fi connected — Bench Mode (waiting for `MLX90640`)
- **Dim green**: Wi-Fi + `MLX90640` ready (burner cool)
- **Warm amber**: Wok actively hot (`>= 180°F`)
- **Purple blink**: OTA firmware upload in progress
- **Red flash**: Stove Watch alarm (unattended hot burner or runaway pan `> 515°F`)

## Commands

```bash
# 1. Run host unit tests (ROI 90th-percentile filter + Stove Watch FSM)
pio test -e native

# 2. Build & flash over USB-C
pio run -e usb -t upload

# 3. Cross-VLAN HTTP Push OTA
pio run -e ota -t upload
# (override host/IP with OTA_IP=192.168.x.x pio run -e ota -t upload)

# 4. Live Web Dashboard & API
open http://rangethermo.lan/
curl http://rangethermo.lan/api/status
curl http://rangethermo.lan/i2c
curl http://rangethermo.lan/beep
curl http://rangethermo.lan/alarm
```

## 3D Enclosure
Generate watertight Bambu-Studio-ready `.stl` files (`wok_case_assembly.stl`, `wok_case_front.stl`, `wok_case_rear.stl`):

```bash
.venv-cad/bin/python cad/generate_case.py
```
