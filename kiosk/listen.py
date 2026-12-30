"""Speech to text, on this box, with Vosk. Sound is turned into words and thrown away."""
from __future__ import annotations

import json
from pathlib import Path


class Listener:
    def __init__(self, model: Path):
        from vosk import KaldiRecognizer, Model, SetLogLevel

        SetLogLevel(-1)
        self._new = lambda: KaldiRecognizer(self._model, 16000)
        self._model = Model(str(model))

    def text(self, pcm: bytes) -> str:  # 16-bit mono at 16 kHz
        r = self._new()
        r.AcceptWaveform(pcm)
        return json.loads(r.FinalResult()).get("text", "")


class DemoListener:
    def text(self, pcm: bytes) -> str:
        return "where does the cuff go"
