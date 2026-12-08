#!/usr/bin/env python3
"""Bench engine simulator: makes a laptop + USB-CAN adapter behave like a
running diesel engine, so the display can be tested without an engine.

It sends standard SAE J1939 engine messages (rpm, temperatures, pressures,
battery, hours, fuel rate, gearbox) and DM1 fault codes, or NMEA 2000 engine
messages, at 250 kbit/s.

Examples
  # Seeed USB-CAN Analyzer on Windows (COM port) - J1939, two engines
  python engine_sim.py --interface seeedstudio --channel COM5

  # CANable / candleLight (gs_usb) adapter
  python engine_sim.py --interface gs_usb --channel 0

  # Linux SocketCAN (e.g. PEAK, CANable with slcan/gs_usb driver)
  python engine_sim.py --interface socketcan --channel can0

  # NMEA 2000 instead of J1939, one engine, force an overheat fault
  python engine_sim.py --interface seeedstudio --channel COM5 --n2k --engines 1 --fault overheat

  # No hardware: print frames to the screen
  python engine_sim.py --interface virtual --print

Requires:  pip install python-can  (and pyserial for seeedstudio/slcan)

Bench wiring: adapter CAN-H -> display CAN-H, CAN-L -> CAN-L, GND -> GND,
120 ohm termination at both ends (the display has a termination switch).
Set the display's CAN mode to "Normal" for bench tests: with only two devices
on the bus, someone has to acknowledge the frames.
"""
import argparse
import math
import struct
import sys
import time

try:
    import can
except ImportError:
    sys.exit("python-can is not installed: pip install python-can pyserial")


def j1939_id(priority, pgn, source, dest=0xFF):
    pf = (pgn >> 8) & 0xFF
    p = pgn & 0x3FFFF
    if pf < 240:
        p = (p & 0x3FF00) | dest
    return ((priority & 7) << 26) | (p << 8) | source


def u8(v):
    return max(0, min(250, int(round(v))))


def u16(v):
    return max(0, min(64255, int(round(v))))


class Engine:
    """Simple engine model following a repeating 2-minute run."""

    def __init__(self, index, fault):
        self.i = index
        self.fault = fault
        self.hours = 1843.25 + index * 12.5

    def state(self, t):
        c = t % 120.0
        wob = math.sin(t * 1.7 + self.i) * 0.5 + math.sin(t * 0.37 + self.i * 2) * 0.5

        def ease(a, b, x):
            x = max(0.0, min(1.0, x))
            return a + (b - a) * x * x * (3 - 2 * x)

        if c < 3:
            rpm = ease(0, 720, c / 3)
        elif c < 15:
            rpm = 720
        elif c < 30:
            rpm = ease(720, 2350, (c - 15) / 15)
        elif c < 100:
            rpm = 2350
        elif c < 112:
            rpm = ease(2350, 720, (c - 100) / 12)
        else:
            rpm = 720
        rpm = rpm * (1.0 if self.i == 0 else 0.97) + wob * 18
        r = rpm / 2350.0
        hot = self.fault == "overheat" or (self.fault == "auto" and self.i == 0 and 60 <= c < 95)
        cool = ease(28, 82, c / 50)
        if hot:
            cool = 104.0 if self.fault == "overheat" else (ease(82, 104, (c - 60) / 20) if c < 85 else ease(104, 84, (c - 85) / 20))
        low_oil = self.fault == "lowoil"
        return dict(
            rpm=rpm,
            load=8 + 62 * r * r + wob * 2,
            boost=5 + 175 * r ** 3 + wob * 3,
            fuel=2.5 + 58 * r ** 3 + wob,
            oil=(60 if low_oil else 180 + 240 * r) if rpm > 100 else 0,
            oil_t=cool + 6 * r,
            egt=160 + 330 * r * r + wob * 6,
            intake=32 + 18 * r,
            coolant=cool + wob * 0.4,
            battery=14.1 + wob * 0.05 if rpm > 400 else 12.6,
            gbx_p=1900 + 300 * r if rpm > 400 else 0,
            gbx_t=ease(25, 68, c / 70),
            overheat=hot and cool > 100,
            water=self.fault == "water" or (self.fault == "auto" and self.i == 0 and 70 <= c < 100),
            low_oil=low_oil and rpm > 400,
        )


def send(bus, arb_id, data, show):
    data = bytes(data) + b"\xff" * (8 - len(data))
    msg = can.Message(arbitration_id=arb_id, data=data[:8], is_extended_id=True)
    bus.send(msg)
    if show:
        print(f"{arb_id:08X}  {data[:8].hex(' ').upper()}")


def j1939_frames(bus, eng, s, slot, show):
    sa = eng.i
    # 100 ms: EEC1 (rpm, torque), EEC2 (load)
    d = bytearray(b"\xff" * 8)
    d[2] = u8(s["load"] + 125)
    d[3:5] = struct.pack("<H", u16(s["rpm"] / 0.125))
    send(bus, j1939_id(3, 61444, sa), d, show)
    d = bytearray(b"\xff" * 8)
    d[2] = u8(s["load"])
    send(bus, j1939_id(3, 61443, sa), d, show)

    if slot % 5 == sa:  # 500 ms
        d = bytearray(b"\xff" * 8)
        d[1] = u8(s["boost"] / 2)
        d[2] = u8(s["intake"] + 40)
        d[5:7] = struct.pack("<H", u16((s["egt"] + 273) / 0.03125))
        send(bus, j1939_id(6, 65270, sa), d, show)  # IC1
        d = bytearray(b"\xff" * 8)
        d[0] = u8(380 / 4)
        d[2] = u8(85 / 0.4)
        d[3] = u8(s["oil"] / 4)
        d[7] = u8(98 / 0.4)
        send(bus, j1939_id(6, 65263, sa), d, show)  # EFL/P1
        d = bytearray(b"\xff" * 8)
        d[0:2] = struct.pack("<H", u16(s["fuel"] / 0.05))
        send(bus, j1939_id(6, 65266, sa), d, show)  # LFE1

    if slot % 10 == sa * 2 + 1:  # 1 s
        d = bytearray(b"\xff" * 8)
        d[0] = u8(s["coolant"] + 40)
        d[1] = u8(38 + 40)
        d[2:4] = struct.pack("<H", u16((s["oil_t"] + 273) / 0.03125))
        send(bus, j1939_id(6, 65262, sa), d, show)  # ET1
        d = bytearray(b"\xff" * 8)
        d[2:4] = struct.pack("<H", u16(s["battery"] / 0.05))
        d[4:6] = struct.pack("<H", u16((s["battery"] - 0.15) / 0.05))
        send(bus, j1939_id(6, 65271, sa), d, show)  # VEP1
        d = bytearray(b"\xff" * 8)
        d[3] = u8(s["gbx_p"] / 16)
        d[4:6] = struct.pack("<H", u16((s["gbx_t"] + 273) / 0.03125))
        send(bus, j1939_id(6, 65272, 3 + sa), d, show)  # TRF1 from gearbox ECU

        # DM1 active faults
        dtcs = []
        if s["overheat"]:
            dtcs.append((110, 0, 1))
        if s["water"]:
            dtcs.append((97, 15, 3))
        if s["low_oil"]:
            dtcs.append((100, 1, 1))
        lamps = 0
        if s["overheat"] or s["low_oil"]:
            lamps |= 1 << 4
        if dtcs:
            lamps |= 1 << 2
        body = bytearray([lamps, 0xFF])
        for spn, fmi, oc in dtcs:
            body += bytes([spn & 0xFF, (spn >> 8) & 0xFF, ((spn >> 16) & 7) << 5 | fmi, oc & 0x7F])
        if len(dtcs) <= 1:
            if not dtcs:
                body += b"\x00\x00\x00\x00"
            send(bus, j1939_id(6, 65226, sa), body, show)
        else:  # multi-packet BAM
            size = len(body)
            packets = (size + 6) // 7
            send(bus, j1939_id(7, 60416, sa), [32, size & 0xFF, size >> 8, packets, 0xFF, 0xCA, 0xFE, 0x00], show)
            for p in range(packets):
                chunk = body[p * 7:(p + 1) * 7]
                send(bus, j1939_id(7, 60160, sa), bytes([p + 1]) + chunk + b"\xff" * (7 - len(chunk)), show)
                time.sleep(0.05)

    if slot % 50 == sa * 7:  # 5 s: engine hours
        d = bytearray(b"\xff" * 8)
        d[0:4] = struct.pack("<I", int(eng.hours / 0.05))
        send(bus, j1939_id(6, 65253, sa), d, show)


fp_seq = 0


def n2k_frames(bus, eng, s, slot, show):
    global fp_seq
    sa = 0x10 + eng.i
    d = struct.pack("<BHHbH", eng.i, u16(s["rpm"] / 0.25), u16(s["boost"] * 10), 0x7F, 0xFFFF)
    send(bus, j1939_id(2, 127488, sa), d, show)
    if slot % 5 == eng.i:
        st1 = (1 << 1 if s["overheat"] else 0) | (1 << 8 if s["water"] else 0) | (1 << 2 if s["low_oil"] else 0)
        p = struct.pack(
            "<BHHHhhIHHBHHbb",
            eng.i,
            u16(s["oil"] * 10),
            u16((s["oil_t"] + 273.15) * 10),
            u16((s["coolant"] + 273.15) * 100),
            int(s["battery"] * 100),
            int(s["fuel"] * 10),
            int(eng.hours * 3600),
            0xFFFF,
            0xFFFF,
            0xFF,
            st1,
            0,
            int(s["load"]),
            0x7F,
        )
        seq = fp_seq & 7
        fp_seq += 1
        frames = [bytes([seq << 5, len(p)]) + p[:6]]
        rest = p[6:]
        n = 1
        while rest:
            frames.append(bytes([seq << 5 | n]) + rest[:7])
            rest = rest[7:]
            n += 1
        for f in frames:
            send(bus, j1939_id(2, 127489, sa), f, show)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--interface", default="virtual", help="python-can interface: seeedstudio, gs_usb, slcan, pcan, socketcan, virtual")
    ap.add_argument("--channel", default="0", help="COM port / device / channel")
    ap.add_argument("--bitrate", type=int, default=250000)
    ap.add_argument("--engines", type=int, default=2, choices=[1, 2])
    ap.add_argument("--n2k", action="store_true", help="send NMEA 2000 instead of J1939")
    ap.add_argument("--fault", default="auto", choices=["auto", "none", "overheat", "lowoil", "water"],
                    help="auto = overheat + water-in-fuel on engine 1 every 2 minutes")
    ap.add_argument("--print", action="store_true", help="print every frame")
    a = ap.parse_args()

    kwargs = dict(interface=a.interface, channel=a.channel, bitrate=a.bitrate)
    if a.interface == "seeedstudio":
        kwargs["baudrate"] = 2000000
    bus = can.Bus(**kwargs)
    engines = [Engine(i, a.fault) for i in range(a.engines)]
    print(f"Simulating {a.engines} engine(s), {'NMEA 2000' if a.n2k else 'J1939'} at {a.bitrate} bit/s. Ctrl+C to stop.")
    t0 = time.monotonic()
    slot = 0
    try:
        while True:
            t = time.monotonic() - t0
            for e in engines:
                e.hours += 0.1 / 3600
                s = e.state(t)
                (n2k_frames if a.n2k else j1939_frames)(bus, e, s, slot, a.print)
            if slot % 10 == 0 and not a.print:
                s = engines[0].state(t)
                print(f"\r t={t:6.1f}s  rpm={s['rpm']:6.0f}  coolant={s['coolant']:5.1f}C  oil={s['oil']:5.0f}kPa ", end="", flush=True)
            slot += 1
            time.sleep(max(0.0, t0 + slot * 0.1 - time.monotonic()))
    except KeyboardInterrupt:
        print("\nstopped")
    finally:
        bus.shutdown()


if __name__ == "__main__":
    main()
