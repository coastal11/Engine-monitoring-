# Hardware: shopping list, wiring and suppliers

Prices are in AUD including GST and were found in December 2026 search
results. Check them at checkout.

## Prototype shopping list (about A$240)

| Item | Recommended source | Approx. | Notes |
|---|---|---|---|
| **Waveshare ESP32-S3-Touch-LCD-4.3B** (4.3", 800×480, CAN, 7–36 V) | Core Electronics (NSW), part WS-28141 | A$79–83 | 1–3 day delivery to QLD. Also sold by Waveshare direct for US$37–44 plus shipping. Get the **"B"** version, which has CAN. The "-BOX" (SKU 28141) has a plastic case with 75 mm mounting holes. Check which one Core is selling. |
| **Seeed USB-CAN Analyzer** (114991193) | Pakronics (AU) | A$53 | For bench testing from a laptop. Works with `tools/engine_sim.py --interface seeedstudio`. Shows up as a COM port, so no driver is needed. |
| **J1939 Type 2 (green) 9-pin pigtail**, female, open end | Fruugo / eBay / AliExpress | about A$35 | Plugs into the engine's diagnostic port. A Type 2 (green) plug also fits Type 1 (black) sockets. |
| **Actisense A2K-FFC-SM** field-fit NMEA 2000 Micro-C male | Blue Bottle Marine | A$55 | For connecting to an NMEA 2000 backbone. |
| **NMEA 2000 terminator** | Blue Bottle Marine (C-Zone) | A$15 | Only needed for a stand-alone bench network. |

Optional extras:
- Actisense 1 m drop cable (A$67).
- A Waveshare 5" ESP32-S3-Touch-LCD-5B (US$40) as a second test unit.
- A Deutsch HD10-9-1939PE housing (A$23 at RS or element14) to make up harnesses.

Cheaper alternatives:
- **Waveshare USB-CAN-A** (A$33 at Core Electronics). It may not work with
  python-can, so it's not recommended.
- **CANable 2.0 / Innomaker USB2CAN** (gs_usb). On Windows these need the
  WinUSB driver installed with Zadig.

## Wiring

The display's screw terminal has **CANH, CANL and GND**. Power goes to the
**7–36 V DC** input.

### J1939 engine diagnostic plug (Deutsch 9-pin, SAE J1939-13)

| Pin | Signal | Connect to |
|---|---|---|
| A | Ground | Display GND (power and CAN ground) |
| B | Battery + (unswitched) | Display 7–36 V input, through a 2 A fuse |
| C | CAN High | Display CANH |
| D | CAN Low | Display CANL |
| E | CAN shield | Leave unconnected at the display end |
| F–J | J1708 / OEM | Not used |

The J1939 backbone is already terminated at both ends with 120 Ω. **Turn the
display's termination switch OFF** when connecting to an engine. On a bench
with only the display and the USB adapter, turn it ON, and terminate the
adapter end as well.

### NMEA 2000 (Micro-C, 5-pin)

| Pin | Wire colour | Signal | Connect to |
|---|---|---|---|
| 1 | Bare | Shield | Not connected |
| 2 | Red | NET-S (+12 V) | Display 7–36 V input |
| 3 | Black | NET-C (0 V) | Display GND |
| 4 | White | NET-H (CAN High) | Display CANH |
| 5 | Blue | NET-L (CAN Low) | Display CANL |

Terminator switch **OFF**, because the backbone has its own terminators. Leave
the display in **Listen only** mode.

### Gateways for engines without J1939 access

- **Volvo Penta EVC:** Volvo Penta NMEA 2000 gateway, connected to the EVC
  multilink hub.
- **Mercury / Mercury Diesel:** SmartCraft-to-NMEA 2000 gateway (VesselView
  Link or a SmartCraft gateway module).
- **Yamaha:** Command Link-to-NMEA 2000 gateway. **Suzuki, Honda:** the
  maker's NMEA 2000 engine interface.

## Production hardware (later)

The 4.3B is a development board. It is **not waterproof and not bright enough
for direct sun**, so for units you sell:

1. **Sealed enclosure for the Waveshare board:** an IP67 enclosure with a
   bonded window, as an interim step.
2. **Chinese OEM 4.3"/5" CAN displays:**
   - Hunan SonnePower SPD-043-Ex: 2× CAN, optional 1000-nit panel, IP65 front, programmed in CODESYS.
   - The lstransformer / Made-in-China range.
   - Shanghai Smart Control (Alibaba "hyipowers").

   Most of these are programmed in CODESYS rather than C. Ask each supplier
   for an **IP67 test report**, **at least 1000 nits**, **2× CAN**, a
   **9–32 V** input with load-dump protection, **CE/RCM** certificates,
   **whether you can load your own firmware**, and a single-unit sample price.
3. **Custom ODM build:** a factory puts the ESP32-S3 design behind a bonded,
   sunlight-readable 4.3–5" panel in an IP67 housing, so this firmware carries
   over unchanged.

For comparison, branded equivalents cost about US$764 (Veratron OceanLink
4.3") and US$1,214 (Murphy PV450).
