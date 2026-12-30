"""Encrypted storage. Everything personal goes through here, and is encrypted with AES-256-GCM before it touches the disk."""
from __future__ import annotations

import json
import os
import secrets
import tempfile
import threading
import time
from pathlib import Path

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

KEEP_VITALS_DAYS = 365


class Store:
    def __init__(self, folder: Path):
        folder.mkdir(parents=True, exist_ok=True)
        self._file = folder / "kiosk.enc"
        self._key = AESGCM(self._load_key(folder / "kiosk.key"))
        self._lock = threading.RLock()
        self.data: dict = {"people": {}, "vitals": [], "address": ""}
        if self._file.exists():
            raw = self._file.read_bytes()
            self.data = json.loads(self._key.decrypt(raw[:12], raw[12:], b"kiosk-v1"))

    @staticmethod
    def _load_key(path: Path) -> bytes:
        if path.exists():
            return path.read_bytes()
        key = secrets.token_bytes(32)
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(key)
        return key

    def save(self) -> None:
        with self._lock:
            nonce = secrets.token_bytes(12)
            blob = nonce + self._key.encrypt(nonce, json.dumps(self.data).encode(), b"kiosk-v1")
            fd, tmp = tempfile.mkstemp(dir=self._file.parent)
            with os.fdopen(fd, "wb") as f:
                f.write(blob)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, self._file)

    def person(self, i: int) -> dict:
        return self.data["people"].setdefault(str(i), {"name": f"Person {i + 1}", "save_vitals": False, "ask_ai": False, "face": None})

    def update_person(self, i: int, **changes) -> None:
        with self._lock:
            self.person(i).update(changes)
            self.save()

    def add_vital(self, i: int, reading: dict) -> None:
        with self._lock:
            cut = time.time() - KEEP_VITALS_DAYS * 86400
            self.data["vitals"] = [v for v in self.data["vitals"] if v["at"] > cut] + [{"person": i, **reading}]
            self.save()

    def vitals(self, i: int) -> list[dict]:
        return [v for v in self.data["vitals"] if v["person"] == i]

    def forget(self, i: int) -> None:
        """Deletes a person's readings and face data. The dispenser keeps its own dose log, as that protects them."""
        with self._lock:
            self.data["vitals"] = [v for v in self.data["vitals"] if v["person"] != i]
            self.person(i).update(face=None, save_vitals=False, ask_ai=False)
            self.save()
