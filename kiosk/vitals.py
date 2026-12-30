"""Reads the blood pressure monitor and the thermometer over Bluetooth, and explains the numbers in plain words."""
from __future__ import annotations

import asyncio
import math
import random
import time

BP_SERVICE, BP_MEASUREMENT = "00001810-0000-1000-8000-00805f9b34fb", "00002a35-0000-1000-8000-00805f9b34fb"
TEMP_SERVICE, TEMP_MEASUREMENT = "00001809-0000-1000-8000-00805f9b34fb", "00002a1c-0000-1000-8000-00805f9b34fb"


def sfloat(lo: int, hi: int) -> float:
    """IEEE 11073 16-bit float, used by blood pressure monitors."""
    raw = lo | hi << 8
    m, e = raw & 0x0FFF, raw >> 12
    if m in (0x07FF, 0x0800, 0x07FE, 0x0802, 0x0801):
        return math.nan  # the monitor couldn't get a reading
    return (m - 0x1000 if m >= 0x0800 else m) * 10.0 ** (e - 16 if e >= 8 else e)


def float32(b: bytes) -> float:
    """IEEE 11073 32-bit float, used by thermometers."""
    m, e = int.from_bytes(b[:3], "little"), b[3]
    if m in (0x7FFFFF, 0x800000, 0x7FFFFE, 0x800002, 0x800001):
        return math.nan
    return (m - 0x1000000 if m >= 0x800000 else m) * 10.0 ** (e - 256 if e >= 128 else e)


def parse_bp(b: bytes) -> dict:
    if len(b) < 7:
        raise ValueError("short blood pressure reading")
    flags = b[0]
    k = 7.50062 if flags & 1 else 1.0  # kPa to mmHg
    sys, dia = sfloat(b[1], b[2]) * k, sfloat(b[3], b[4]) * k
    at, pulse, status = 7, None, 0
    if flags & 2:
        at += 7
    if flags & 4:
        if len(b) < at + 2:
            raise ValueError("short blood pressure reading")
        p = sfloat(b[at], b[at + 1])
        pulse = None if math.isnan(p) else round(p)
        at += 2
    if flags & 8:
        at += 1
    if flags & 16 and len(b) >= at + 2:
        status = b[at] | b[at + 1] << 8
    if math.isnan(sys) or math.isnan(dia) or not (50 <= sys <= 300 and 20 <= dia <= 200 and dia < sys):
        raise ValueError("the monitor couldn't get a reading")
    notes = [t for bit, t in ((1, "you moved"), (2, "the cuff was loose"), (4, "an uneven pulse was seen"), (32, "the arm was at the wrong height")) if status & bit]
    return {"kind": "bp", "sys": round(sys), "dia": round(dia), "pulse": pulse, "notes": notes}


def parse_temp(b: bytes) -> dict:
    if len(b) < 5:
        raise ValueError("short temperature reading")
    t = float32(b[1:5])
    c = (t - 32) / 1.8 if b[0] & 1 else t
    if math.isnan(c) or not 30 <= c <= 45:
        raise ValueError("the thermometer couldn't get a reading")
    return {"kind": "temp", "c": round(c, 1), "f": round(c * 1.8 + 32, 1)}


def typed_bp(sys: int, dia: int, pulse: int | None) -> dict:
    if not (50 <= sys <= 300 and 20 <= dia <= 200 and dia < sys and (pulse is None or 25 <= pulse <= 250)):
        raise ValueError("Those numbers don't look right. The top number is always the bigger one.")
    return {"kind": "bp", "sys": sys, "dia": dia, "pulse": pulse, "notes": []}


def typed_temp(f: float) -> dict:
    if not 86 <= f <= 113:
        raise ValueError("That doesn't look right. Type the temperature in °F.")
    return {"kind": "temp", "c": round((f - 32) / 1.8, 1), "f": round(f, 1)}


def explain(r: dict, age: int) -> dict:
    """Plain words for adults and teens. Not a diagnosis. `level` is ok, watch, or urgent; urgent opens the emergency screen's advice."""
    if r["kind"] == "temp":
        f = r["f"]
        if f >= 104 or f < 95:
            return {"level": "urgent", "text": "That's far from normal. Take it again now. If it's the same, get medical help right away."}
        if f >= 100.4:
            return {"level": "watch", "text": "That's in the fever range. Rest and drink fluids. Call a doctor if it reaches 103 °F, lasts over 3 days, or you feel very unwell."}
        return {"level": "ok", "text": "That's in the usual range."}
    s, d = r["sys"], r["dia"]
    if age < 18:
        return {"level": "urgent" if s > 180 or d > 120 else "watch", "text": "Normal numbers for under-18s depend on age and height, so show this reading to their doctor."}
    if s > 180 or d > 120:
        return {"level": "urgent", "text": "That's very high. Rest for a few minutes and measure again. Call 911 now if you have chest pain, trouble breathing, back pain, "
                                           "weakness, numbness, vision changes or trouble speaking. If it's still this high, call a doctor right away."}
    if s < 90 or d < 60:
        return {"level": "watch", "text": "That's on the low side. If you feel dizzy or faint, sit down and call a doctor."}
    if s >= 130 or d >= 80:
        return {"level": "watch", "text": "That's in the high range. One reading doesn't mean you have high blood pressure. Measure on other days too, and show a doctor."}
    if s >= 120:
        return {"level": "watch", "text": "That's a little above the usual range. Measure again another day."}
    return {"level": "ok", "text": "That's in the usual range."}


async def measure_demo(kind: str, high: bool = False) -> dict:
    """Builds the same bytes a real monitor sends, then reads them with the real code."""
    await asyncio.sleep(2.5)
    if kind == "temp":
        return parse_temp(bytes([1]) + round((101.3 if high else random.uniform(97.6, 98.9)) * 10).to_bytes(3, "little") + bytes([0xFF]))
    s, d, p = (186, 122, 96) if high else (random.randint(108, 119), random.randint(66, 78), random.randint(60, 78))
    return parse_bp(bytes([0b10100, s, 0, d, 0, (s + 2 * d) // 3, 0, p, 0, 0, 0]))


async def measure_ble(kind: str, address: str, timeout: float = 120) -> dict:
    """Waits for a paired monitor to wake up and send its reading. Pair it first: see README.md."""
    from bleak import BleakClient, BleakScanner

    if not address:
        raise RuntimeError("no device is set for this")
    char, parse = (BP_MEASUREMENT, parse_bp) if kind == "bp" else (TEMP_MEASUREMENT, parse_temp)
    device = await BleakScanner.find_device_by_address(address, timeout=timeout)
    if not device:
        raise RuntimeError("the monitor didn't wake up")
    got: asyncio.Queue[bytes] = asyncio.Queue()
    async with BleakClient(device) as c:
        await c.start_notify(char, lambda _, data: got.put_nowait(bytes(data)))
        newest = await asyncio.wait_for(got.get(), 60)
        while True:  # it sends any stored readings first, so keep the last one
            try:
                newest = await asyncio.wait_for(got.get(), 2)
            except asyncio.TimeoutError:
                return parse(newest)


def stamp(r: dict) -> dict:
    return {**r, "at": time.time()}
