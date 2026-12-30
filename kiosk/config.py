"""Settings, from environment variables or a file named kiosk.env beside README.md. Demo mode needs none of them."""
from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


@dataclass
class Config:
    demo: bool = False
    port: int = 8080
    lanes: int = 2  # the prototype has two medicine lanes of four tubes. Match these to controller/platformio.ini.
    tubes: int = 4
    demo_bluetooth: bool = False  # the demo pretends the monitors send their own readings
    data: Path = ROOT / "data"
    controller_port: str = "/dev/ttyUSB0"
    bp_address: str = ""
    temp_address: str = ""
    mychart_base: str = ""
    mychart_client_id: str = ""
    vosk_model: str = ""
    face_models: str = ""
    telehealth_url: str = ""
    call_host: str = ""  # this kiosk's name on the home network, once it has a certificate
    call_cert: str = ""
    call_key: str = ""

    def sends(self, kind: str) -> bool:
        """Whether this monitor sends its reading by itself. If not, the person types it in."""
        return self.demo_bluetooth if self.demo else bool(self.bp_address if kind == "bp" else self.temp_address)

    @classmethod
    def load(cls, demo: bool, data: Path | None = None) -> "Config":
        file = ROOT / "kiosk.env"
        if file.exists():
            for line in file.read_text(encoding="utf-8").splitlines():
                k, eq, v = line.partition("=")
                if eq and not k.strip().startswith("#"):
                    os.environ.setdefault(k.strip(), v.split(" #")[0].strip())
        c = cls(demo=demo)
        for name in ("controller_port", "bp_address", "temp_address", "mychart_base", "mychart_client_id", "vosk_model", "face_models", "telehealth_url", "call_host", "call_cert", "call_key"):
            setattr(c, name, os.environ.get("KIOSK_" + name.upper(), getattr(c, name)))
        c.lanes, c.tubes = int(os.environ.get("KIOSK_LANES", c.lanes)), int(os.environ.get("KIOSK_TUBES", c.tubes))
        c.data = data or Path(os.environ.get("KIOSK_DATA", str(ROOT / ("data-demo" if demo else "data"))))
        return c
