"""Family video calls. The two browsers send picture and sound straight to each other, encrypted. This only introduces them."""
from __future__ import annotations

import secrets
import time
from pathlib import Path

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.responses import HTMLResponse
from fastapi.staticfiles import StaticFiles

GOOD_FOR_SEC, WRONG_TRIES = 900, 10


class Calls:
    def __init__(self):
        self._code: str | None = None
        self._until = 0.0
        self._wrong = 0
        self._ends: dict[str, WebSocket] = {}

    @property
    def active(self) -> bool:
        return len(self._ends) == 2

    def new(self) -> str:
        self._code, self._until, self._wrong = f"{secrets.randbelow(10**8):08d}", time.monotonic() + GOOD_FOR_SEC, 0
        return self._code

    def _ok(self, code: str) -> bool:
        if not self._code or time.monotonic() > self._until or self._wrong >= WRONG_TRIES:
            return False
        if secrets.compare_digest(self._code.encode(), code.encode()):
            return True
        self._wrong += 1
        return False

    async def end(self) -> None:
        self._code = None
        for ws in list(self._ends.values()):
            try:
                await ws.close()
            except RuntimeError:
                pass
        self._ends.clear()

    def add_routes(self, app: FastAPI, web: Path, visitor: bool) -> None:
        if visitor:
            @app.get("/call")
            async def page():
                return HTMLResponse((web / "call.html").read_text(encoding="utf-8"))

        @app.websocket("/callws/{code}/{end}")
        async def meet(ws: WebSocket, code: str, end: str):
            if end not in ("kiosk", "visitor") or not self._ok(code) or end in self._ends:
                return await ws.close(4403)
            await ws.accept()
            self._ends[end] = ws
            other = "visitor" if end == "kiosk" else "kiosk"
            try:
                if other in self._ends:
                    await self._ends["kiosk"].send_json({"type": "joined"})
                while True:
                    text = await ws.receive_text()
                    if len(text) < 100_000 and other in self._ends:
                        await self._ends[other].send_text(text)
            except (WebSocketDisconnect, RuntimeError):
                pass
            finally:
                if self._ends.get(end) is ws:
                    del self._ends[end]
                if other in self._ends:
                    try:
                        await self._ends[other].send_json({"type": "bye"})
                    except RuntimeError:
                        pass


def visitor_app(calls: Calls, web: Path) -> FastAPI:
    """The only part that phones on the home network can reach: a call page that needs a one-time code."""
    app = FastAPI(docs_url=None, redoc_url=None, openapi_url=None)
    calls.add_routes(app, web, visitor=True)

    class Only(StaticFiles):
        async def get_response(self, path, scope):
            return await super().get_response(path if path in ("call.js", "style.css") else "missing", scope)

    app.mount("/", Only(directory=web))
    return app
