"""Talks to the dispenser controller: the real one over USB, or the pretend one in demo mode."""
from __future__ import annotations

import itertools
import queue
import shutil
import subprocess
import threading
from pathlib import Path
from typing import Callable

ROOT = Path(__file__).resolve().parent.parent
CODES_OK = "OK"


def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def frame(body: str) -> bytes:
    return f"{body}*{crc16(body.encode('ascii')):04X}\n".encode("ascii")


def unframe(line: str) -> str | None:
    body, star, crc = line.strip().rpartition("*")
    if not star or len(crc) != 4:
        return None
    try:
        return body if int(crc, 16) == crc16(body.encode("ascii")) else None
    except (ValueError, UnicodeEncodeError):
        return None


class Refused(Exception):
    def __init__(self, code: str, wait: int = 0):
        super().__init__(code)
        self.code, self.wait = code, wait


class LinkLost(Exception):
    pass


class Link:
    def __init__(self, on_event: Callable[[str], None]):
        self.on_event = on_event
        self._seq = itertools.count(1)
        self._lock = threading.Lock()
        self._replies: queue.Queue[tuple[int, list[str]]] = queue.Queue()

    # Each kind of link supplies these two.
    def _write(self, data: bytes) -> None: ...
    def _read_line(self) -> str: ...

    def start(self) -> None:
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self) -> None:
        while True:
            try:
                line = self._read_line()
            except Exception:  # unplugged, or the program ended
                line = ""
            if not line:
                self.on_event("LINK_LOST")
                return
            body = unframe(line)
            if body is None:
                continue
            if body.startswith("! "):
                self.on_event(body[2:])
                continue
            words = body.split()
            if words and words[0].isdigit():
                self._replies.put((int(words[0]), words[1:]))

    def ask(self, *words: object, timeout: float = 3.0) -> list[list[str]]:
        """Sends one command. Returns its rows. Raises Refused with the controller's own reason."""
        text = [str(w) for w in words]
        if any(not w or any(c in w for c in " *\r\n") or not w.isascii() for w in text):
            raise Refused("BAD_REQUEST")
        with self._lock:
            seq = next(self._seq)
            rows: list[list[str]] = []
            try:
                self._write(frame(f"{seq} {' '.join(text)}"))
            except Exception as e:
                raise LinkLost(str(e)) from e
            while True:
                try:
                    got, reply = self._replies.get(timeout=timeout)
                except queue.Empty:
                    raise LinkLost("no answer") from None
                if got != seq or not reply:
                    continue
                if reply[0] == "ROW":
                    rows.append(reply[1:])
                elif reply[0] == "OK":
                    return rows + [reply[1:]] if len(reply) > 1 else rows
                else:
                    raise Refused(reply[1] if len(reply) > 1 else "BAD_REQUEST", int(reply[2]) if len(reply) > 2 else 0)

    def status(self) -> dict:
        r = self.ask("STATUS")[-1]
        return {"time": int(r[0]), "phase": int(r[1]), "fault": r[2], "door": r[3] == "1", "clock": r[4] == "1", "tray": r[5] == "1",
                "temp": float(r[6]) if r[6] not in ("nan", "-nan") else None, "stock": [int(x) for x in r[7:15]]}


class SerialLink(Link):
    def __init__(self, port: str, on_event: Callable[[str], None]):
        super().__init__(on_event)
        import serial

        self._port = serial.Serial()
        self._port.port, self._port.baudrate, self._port.timeout = port, 115200, None
        # The board uses these two lines to restart itself, so leave them alone.
        self._port.dtr = self._port.rts = False
        self._port.open()

    def _write(self, data: bytes) -> None:
        self._port.write(data)

    def _read_line(self) -> str:
        return self._port.readline().decode("ascii", "replace")


class SimLink(Link):
    """Runs controller/sim/sim_box, which is the real controller's rules with pretend hardware."""

    def __init__(self, on_event: Callable[[str], None], lanes: int, tubes: int):
        super().__init__(on_event)
        self._p = subprocess.Popen([str(build_sim(lanes, tubes))], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def _write(self, data: bytes) -> None:
        self._p.stdin.write(data)
        self._p.stdin.flush()

    def _read_line(self) -> str:
        return self._p.stdout.readline().decode("ascii", "replace")

    def hands(self, text: str) -> None:
        self._write(f"@{text}\n".encode("ascii"))

    def stop(self) -> None:
        self._p.kill()
        self._p.wait()


def build_sim(lanes: int, tubes: int) -> Path:
    folder = ROOT / "controller" / "sim"
    sources = [folder / "sim_box.cpp", *(ROOT / "controller" / "src").glob("*.h"), ROOT / "controller" / "test" / "fake_hw.h"]
    name = f"sim_box_{lanes}x{tubes}"
    for file in (name + ".exe", name):
        out = folder / file
        if out.exists() and out.stat().st_mtime >= max(s.stat().st_mtime for s in sources):
            return out
    gxx = shutil.which("g++") or shutil.which("clang++")
    if not gxx:
        raise SystemExit("Demo mode needs a C++ compiler (g++) to build the pretend dispenser.")
    subprocess.run([gxx, "-std=gnu++17", "-O2", "-static", f"-DLANES_FITTED={lanes}", f"-DTUBES_PER_LANE={tubes}", "-o", name, "sim_box.cpp", "-lpthread"], cwd=folder, check=True)
    return folder / (name + ".exe" if (folder / (name + ".exe")).exists() else name)
