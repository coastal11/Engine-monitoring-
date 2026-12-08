# Engine Data Monitor

A touchscreen engine display that reads **SAE J1939** and **NMEA 2000** engine
data over CAN: live gauges, alarms, and engine fault codes in plain English.
It is built for marine diesel and petrol engines and runs on a low-cost
ESP32-S3 touchscreen.

![Gauges](docs/screenshots/j1939_1_gauges.png)

| Twin engines | Alarm | Fault codes |
|---|---|---|
| ![Twin](docs/screenshots/j1939_2_twin.png) | ![Alarm](docs/screenshots/j1939_4_alarm_popup.png) | ![Faults](docs/screenshots/j1939_5_faults.png) |

| All engine data | Settings | NMEA 2000 engine warnings |
|---|---|---|
| ![Data](docs/screenshots/j1939_3_data.png) | ![Settings](docs/screenshots/j1939_7_settings.png) | ![N2K](docs/screenshots/n2k_5_faults.png) |

## What it does

- **Gauges:** RPM, coolant temperature, oil pressure, battery voltage and
  boost, plus load, fuel rate and engine hours.
- **Twin engines:** a Port, Starboard or Both view, with up to 4 engines.
- **Engine data page** listing every parameter the engine sends:
  - temperatures: coolant, oil, fuel, intake and exhaust
  - pressures: oil, fuel, coolant and boost
  - levels and electrical: coolant, oil and fuel levels, battery and charging voltage
  - running: rpm, load, torque, fuel rate and hours
  - gearbox oil pressure and temperature
- **Fault codes:** J1939 DM1 active codes are read, including multi-code
  messages that arrive in several parts, and shown with the part name and
  failure type in plain English, for example
  *"Coolant Temperature — SPN 110 FMI 0 — Too high - severe"*. The STOP, WARN,
  MIL and PROTECT lamps are shown too.
- **NMEA 2000 engine warnings,** such as Over Temperature, Low Oil Pressure and
  Water In Fuel.
- **Alarms** with a flashing pop-up and an Acknowledge button:
  - coolant temperature high (warning and alarm levels)
  - low oil pressure while running
  - low or not-charging battery
  - high exhaust temperature
  - hot gearbox
  - engine data lost
  - any fault code
- **Settings:**
  - units: °C/°F and kPa/bar/psi
  - 12/24 V electrical system
  - alarm limits
  - CAN speed: Auto (250k/500k), 250k or 500k
  - **Listen-only** CAN mode, the default, which never transmits on the engine network
  - **Demo mode** for the showroom, with two simulated engines

## Which engines

| Engine | Connection |
|---|---|
| Cummins, Caterpillar, John Deere, Scania, MAN, FPT/Iveco, Perkins, Volvo Penta (industrial / commercial), Yanmar (electronic), Doosan | **J1939**, direct from the engine's 9-pin Deutsch diagnostic plug or the J1939 backbone |
| Volvo Penta EVC | Volvo's NMEA 2000 gateway, then the display |
| Mercury / Mercury Diesel (SmartCraft) | Mercury's SmartCraft–NMEA 2000 gateway, then the display |
| Yamaha, Suzuki, Honda, Evinrude outboards | The maker's NMEA 2000 interface, then the display |
| Any NMEA 2000 network with engine data | Direct |

Both protocols run at 250 kbit/s on the same wiring, so one CAN port reads
either. Some newer J1939 engines use 500 kbit/s; **Auto** finds the right
speed.

**What it can't do:** factory dealer-tool functions. Calibration changes,
guided tests, clearing codes and service resets need the factory tools
(VODIA, CDS G3, Cat ET, INSITE). Those use encrypted, proprietary protocols.
This display reads what the engine broadcasts.

## Hardware

Prototype: a **Waveshare ESP32-S3-Touch-LCD-4.3B** (about A$80), a 4.3" 800×480
touchscreen with CAN on screw terminals and a 7–36 V supply. The full
shopping list, Australian suppliers, wiring and pinouts are in
**[docs/HARDWARE.md](docs/HARDWARE.md)**.

## Flashing the display (no programming tools needed)

> Status: the firmware builds and the UI and decoders are tested on a PC. It has
> not yet run on a real board or a real engine, so expect small fixes on first
> power-up.

1. Plug the display into a computer with a USB-C cable.
2. In Chrome or Edge, open **https://espressif.github.io/esptool-js/**.
3. Click **Connect** and pick the USB serial port.
4. Set the flash address to `0x0` and choose
   `release/engine_data_monitor_waveshare43b_v0.1.0.bin`.
5. Click **Program**. When it finishes, unplug and replug the display.

If it won't connect, hold the **BOOT** button while plugging in the USB cable.

## Bench testing without an engine

`tools/engine_sim.py` makes a laptop with a USB-CAN adapter act like one or
two running engines. They warm up, cruise, overheat and log fault codes on a
2-minute loop.

```
pip install python-can pyserial
python tools/engine_sim.py --interface seeedstudio --channel COM5          # J1939, 2 engines
python tools/engine_sim.py --interface seeedstudio --channel COM5 --n2k    # NMEA 2000
python tools/engine_sim.py --help
```

On the bench, set the display's **CAN mode to Normal**. With only two devices
on the bus, the display has to acknowledge the adapter's frames. On a boat,
leave it on **Listen only**.

## Software layout

| Folder | What |
|---|---|
| `core/` | Portable C++17 engine library. J1939 and NMEA 2000 decoding, DM1 and transport-protocol reassembly, NMEA 2000 fast-packet, the data model, alarms, fault-code text and the engine simulator. It has no hardware dependencies. |
| `ui/` | The LVGL touchscreen interface, shared by the firmware and the PC simulator. |
| `firmware/` | The ESP-IDF project for the Waveshare 4.3B: display, touch, CAN (TWAI) and settings storage. |
| `sim/` | The PC simulator, which shows the same UI in a window, or headless for screenshots. It also builds for the web (`web_main.cpp`). |
| `web/` | The browser demo page. `web/build_demo.sh` builds it into one HTML file using Emscripten. |
| `tests/` | Unit tests for the decoders, alarms and simulator. |
| `tools/` | The bench engine simulator for a USB-CAN adapter. |

### Build on a PC (simulator and tests)

```
git submodule update --init
cmake -S . -B build/host
cmake --build build/host -j
./build/host/test_core                 # unit tests
./build/host/edm_sim                   # simulator window (needs libsdl2-dev)
./build/host/edm_sim --n2k --engines 1 # NMEA 2000, single engine
```

### Build the firmware

Use ESP-IDF v5.5:

```
git submodule update --init
cd firmware
idf.py set-target esp32s3
idf.py build flash monitor
```

## Roadmap

- Test on real engines: Cummins/Cat/Deere J1939, Volvo EVC and Mercury through their gateways.
- Previously active codes (DM2) and fault-code clearing (DM3/DM11) in Normal mode.
- Engine hours request, trip fuel and fuel economy.
- Buzzer or relay output for alarms through the board's isolated outputs.
- 5" and 7" Waveshare boards, then a sealed IP67, sunlight-readable production unit.
- Custom splash screen and branding.
