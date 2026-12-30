"""The kiosk's own web server. The touchscreen shows it full screen. It listens only on this box."""
from __future__ import annotations

import asyncio
import logging
import secrets
import time
from contextlib import asynccontextmanager
from pathlib import Path

from fastapi import FastAPI, HTTPException, Request, WebSocket, WebSocketDisconnect
from fastapi.responses import HTMLResponse, JSONResponse, RedirectResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from . import ai, calls, emergency, faces, listen, medicines, mychart, vitals
from .config import Config
from .link import LinkLost, Refused, SerialLink, SimLink
from .store import Store

WEB = Path(__file__).resolve().parent / "web"
IDLE_SEC = 150
log = logging.getLogger("kiosk")


class Login(BaseModel):
    person: int = Field(ge=0, le=7)
    pin: str = Field(pattern=r"^\d{4,8}$")


class Dose(BaseModel):
    med: int = Field(ge=1, le=8)
    answered: int = Field(ge=0, le=15)
    yes: int = Field(ge=0, le=15)
    pin: str = Field(pattern=r"^\d{4,8}$")
    approver: int | None = Field(default=None, ge=0, le=7)
    approver_pin: str | None = Field(default=None, pattern=r"^\d{4,8}$")


class Taken(BaseModel):
    med: int = Field(ge=1, le=8)
    units: int = Field(ge=1, le=20)
    hours_ago: float = Field(ge=0, le=24)
    pin: str = Field(pattern=r"^\d{4,8}$")


class Ask(BaseModel):
    text: str = Field(min_length=1, max_length=1500)
    share_reading: bool = False
    spot: str | None = None


class Consent(BaseModel):
    save_vitals: bool | None = None
    ask_ai: bool | None = None


class PersonIn(BaseModel):
    person: int = Field(ge=0, le=7)
    name: str = Field(min_length=1, max_length=30)
    born: int = Field(ge=19000101, le=21001231)
    flags: int = Field(ge=0, lt=1 << 22)
    doctor_ok: int = Field(ge=0, le=255)
    adult: bool
    pin: str | None = Field(default=None, pattern=r"^\d{4,8}$")


class Typed(BaseModel):
    sys: int | None = None
    dia: int | None = None
    pulse: int | None = None
    f: float | None = Field(default=None, allow_inf_nan=False)


class Stock(BaseModel):
    med: int = Field(ge=1, le=8)
    count: int = Field(ge=0, le=6)
    expires: int = Field(ge=0, le=21001231)


class Kiosk:
    def __init__(self, config: Config):
        self.config = config
        self.store = Store(config.data)
        self.sockets: set[WebSocket] = set()
        self.loop: asyncio.AbstractEventLoop | None = None
        self.link: SimLink | SerialLink | None = None
        self.person: int | None = None
        self.seen = 0.0
        self.last_reading: dict | None = None
        self.gaps: list[int] = []  # things in this person's MyChart that their kiosk profile lacks
        self.measuring = False
        self.demo_high = False
        self.token = secrets.token_urlsafe(24)
        demo = config.demo
        self.mychart = mychart.DemoMyChart() if demo else (
            mychart.MyChart(config.mychart_base, config.mychart_client_id, f"http://localhost:{config.port}/mychart/callback") if config.mychart_client_id else None)
        self.assistant = ai.DemoAssistant() if demo else self._try("assistant", ai.Assistant)
        self.faces = faces.DemoFaces() if demo else self._try("face recognition", lambda: faces.FaceReader(Path(config.face_models)), config.face_models)
        self.listener = listen.DemoListener() if demo else self._try("speech", lambda: listen.Listener(Path(config.vosk_model)), config.vosk_model)
        self.calls = calls.Calls()

    @staticmethod
    def _try(name: str, make, wanted: object = True):
        if not wanted:
            return None
        try:
            return make()
        except Exception as e:  # one missing extra must not stop the medicine and emergency screens
            log.warning("%s is off: %s", name, type(e).__name__)
            return None

    # ---- the dispenser ----
    def connect(self) -> None:
        try:
            self.link = SimLink(self.from_controller, self.config.lanes, self.config.tubes) if self.config.demo else SerialLink(self.config.controller_port, self.from_controller)
            self.link.start()
        except Exception as e:
            log.error("no dispenser: %s", type(e).__name__)
            self.link = None

    def from_controller(self, text: str) -> None:  # called on the link's own thread
        if text == "LINK_LOST":
            self.link = None
        if self.loop:
            asyncio.run_coroutine_threadsafe(self.tell({"type": "dispenser", "event": self.explain_event(text)}), self.loop)

    @staticmethod
    def explain_event(text: str) -> dict:
        w = text.split()
        what = w[0] if w else ""
        e = {"what": what}
        if what in ("REFUSED", "CONFIRM", "MOVING", "DROPPED") and len(w) >= 3:
            e |= {"person": int(w[1]), "med": int(w[2])}
            if what == "REFUSED":
                e |= {"code": w[3], "text": medicines.REASONS.get(w[3], "The dispenser said no.")}
        if what == "FAULT":
            e |= {"code": w[1], "text": medicines.REASONS["FAULTED"]}
        return e

    async def ask(self, *words: object) -> list[list[str]]:
        if not self.link:
            raise LinkLost("no dispenser")
        return await asyncio.to_thread(self.link.ask, *words)

    async def people(self) -> dict[int, dict]:
        rows = await self.ask("PEOPLE")
        today = int(time.strftime("%Y%m%d"))
        out = {}
        for r in rows:
            i, born = int(r[0]), int(r[1])
            age = (today - born) // 10000
            p = self.store.person(i)
            out[i] = {"id": i, "name": p["name"], "age": age, "group": "child" if age < 12 else "teen" if age < 18 else "adult", "adult": r[4] == "1",
                      "born": born, "flags": int(r[2]), "doctor_ok": int(r[3]), "pin_set": r[5] == "1", "reviewed": int(r[6]),
                      "has_face": bool(p["face"]), "save_vitals": p["save_vitals"], "ask_ai": p["ask_ai"]}
        return out

    async def me(self) -> dict:
        if self.person is None:
            raise HTTPException(401, "Sign in first.")
        self.seen = time.monotonic()
        p = (await self.people()).get(self.person)
        if not p:
            self.leave()
            raise HTTPException(401, "Sign in first.")
        return p

    # ---- the person at the screen ----
    def leave(self) -> None:
        self.person, self.last_reading, self.gaps = None, None, []
        if self.mychart:
            self.mychart.drop()
        if self.assistant:
            self.assistant.clear()

    async def tell(self, msg: dict) -> None:
        for s in list(self.sockets):
            try:
                await s.send_json(msg)
            except Exception:
                self.sockets.discard(s)

    async def watch(self) -> None:
        while True:
            await asyncio.sleep(2)
            if self.person is not None and time.monotonic() - self.seen > IDLE_SEC and not self.measuring and not self.calls.active:
                self.leave()
                try:
                    await self.ask("CANCEL")
                except (LinkLost, Refused):
                    pass
                await self.tell({"type": "left"})
            if not self.link and not self.config.demo:
                await asyncio.to_thread(self.connect)

    async def open_door(self) -> None:
        if not (await asyncio.to_thread(self.link.status) if self.link else {}).get("door"):
            raise Refused("DOOR_CLOSED")


async def seed_demo(k: Kiosk) -> None:
    """A made-up family, set up just as a real one would be: with the service door open."""
    k.link.hands("door 1")
    y = int(time.strftime("%Y"))
    for i, (name, born, adult, pin, flags) in enumerate([("Sam", (y - 41) * 10000 + 410, 1, "2468", 0), ("Riley", (y - 14) * 10000 + 101, 0, "1357", 0),
                                                        ("Kit", (y - 7) * 10000 + 101, 0, "1111", 0), ("Grandma Jo", (y - 71) * 10000 + 101, 1, "9753", 1 << 15)]):
        await k.ask("PERSON", i, born, flags, 0, adult)
        await k.ask("PIN", i, pin)
        k.store.person(i)["name"] = name
    for m in range(1, k.config.lanes + 1):
        await k.ask("STOCK", m, 0 if m == 8 else k.config.tubes if m % 3 else 3, (y + 1) * 10000 + 1231)
    k.store.update_person(0, ask_ai=True, save_vitals=True)
    k.link.hands("door 0")


def create_app(config: Config) -> FastAPI:
    k = Kiosk(config)

    @asynccontextmanager
    async def life(_: FastAPI):
        k.loop = asyncio.get_running_loop()
        await asyncio.to_thread(k.connect)
        if config.demo:
            await seed_demo(k)
        watcher = asyncio.create_task(k.watch())
        yield
        watcher.cancel()
        if isinstance(k.link, SimLink):
            k.link.stop()

    app = FastAPI(lifespan=life, docs_url=None, redoc_url=None, openapi_url=None)
    app.state.kiosk = k

    @app.middleware("http")
    async def guard(request: Request, go):
        # Only this box's own page may use it. A website open in another tab can't, even though it can reach localhost.
        if request.url.hostname not in ("localhost", "127.0.0.1", "testserver"):
            return JSONResponse({"detail": "Wrong address."}, 400)
        if request.url.path.startswith("/api/") and not secrets.compare_digest(request.headers.get("x-kiosk", ""), k.token):
            return JSONResponse({"detail": "Reload the page."}, 403)
        r = await go(request)
        r.headers["Cache-Control"] = "no-store"
        r.headers["X-Content-Type-Options"] = "nosniff"
        r.headers["Referrer-Policy"] = "no-referrer"
        r.headers["Content-Security-Policy"] = ("default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; "
                                                "media-src 'self' blob:; connect-src 'self' ws://localhost:* ws://127.0.0.1:*; frame-ancestors 'none'")
        return r

    @app.exception_handler(Refused)
    async def refused(_: Request, e: Refused):
        return JSONResponse({"code": e.code, "wait": e.wait, "detail": medicines.REASONS.get(e.code, "The dispenser said no.")}, 409)

    @app.exception_handler(LinkLost)
    async def lost(_: Request, e: LinkLost):
        return JSONResponse({"code": "LINK", "wait": 0, "detail": medicines.REASONS["LINK"]}, 503)

    @app.get("/")
    async def page():
        html = (WEB / "index.html").read_text(encoding="utf-8")
        return HTMLResponse(html.replace("%TOKEN%", k.token).replace("%DEMO%", "1" if config.demo else ""))

    @app.websocket("/ws")
    async def events(ws: WebSocket):
        if not secrets.compare_digest(ws.query_params.get("k", ""), k.token):
            return await ws.close(4403)
        await ws.accept()
        k.sockets.add(ws)
        try:
            while True:
                await ws.receive_text()
        except WebSocketDisconnect:
            k.sockets.discard(ws)

    @app.get("/api/state")
    async def state():
        out = {"demo": config.demo, "tubes": config.tubes, "sends": {x: config.sends(x) for x in ("bp", "temp")}, "dispenser": None, "people": [], "me": k.person, "address": k.store.data["address"], "flags": medicines.FLAGS,
               "can": {"ai": bool(k.assistant), "mychart": bool(k.mychart), "faces": bool(k.faces), "listen": bool(k.listener), "telehealth": config.telehealth_url}}
        stock = [0] * 8
        try:
            if k.link:
                out["dispenser"] = await asyncio.to_thread(k.link.status)
                stock = out["dispenser"]["stock"]
                out["people"] = [{x: p[x] for x in ("id", "name", "group", "has_face")} for p in (await k.people()).values()]
        except LinkLost:
            pass
        out["medicines"] = [{**m, "fitted": m["id"] <= config.lanes, "stock": stock[m["id"] - 1], "questions": medicines.questions(m)} for m in medicines.MEDICINES]
        return out

    # ---- who is here ----
    @app.post("/api/login")
    async def login(b: Login):
        await k.ask("LOGIN", b.person, b.pin)
        k.leave()
        k.person, k.seen = b.person, time.monotonic()
        return await mine()

    @app.post("/api/logout")
    async def logout():
        k.leave()
        try:
            await k.ask("CANCEL")  # so nobody else can press the button for a dose that was still waiting
        except (LinkLost, Refused):
            pass
        return {}

    @app.get("/api/me")
    async def mine():
        p = await k.me()
        rows = await k.ask("LOG", p["id"])
        doses = [{"at": int(r[0]), "med": int(r[2]), "units": int(r[3]), "how": {2: "kiosk", 3: "unsure", 4: "elsewhere"}.get(int(r[4]), "unsure")} for r in rows]
        return {**p, "doses": doses[::-1], "vitals": k.store.vitals(p["id"])[::-1][:60], "last_reading": k.last_reading}

    @app.post("/api/touch")
    async def touch():
        k.seen = time.monotonic()
        return {}

    @app.post("/api/consent")
    async def consent(b: Consent):
        p = await k.me()
        if b.ask_ai and p["group"] != "adult":
            raise HTTPException(403, "The assistant is for adults.")
        k.store.update_person(p["id"], **b.model_dump(exclude_none=True))
        return await mine()

    @app.post("/api/forget")
    async def forget():
        k.store.forget((await k.me())["id"])
        return await mine()

    # ---- faces ----
    async def picture(request: Request) -> bytes:
        body = await request.body()
        if not k.faces or not 0 < len(body) < 4_000_000:
            raise HTTPException(400, "No picture.")
        return body

    @app.post("/api/face/who")
    async def who(request: Request):
        n = await asyncio.to_thread(k.faces.numbers, await picture(request))
        known = {i: k.store.person(i)["face"] for i in await k.people() if k.store.person(i)["face"]}
        return {"person": faces.best(n, known) if n else None}

    @app.post("/api/face/learn")
    async def learn(request: Request):
        p = await k.me()
        n = await asyncio.to_thread(k.faces.numbers, await picture(request))
        if not n:
            raise HTTPException(422, "I need to see one face clearly.")
        k.store.update_person(p["id"], face=n)
        return await mine()

    @app.post("/api/face/forget")
    async def unlearn():
        k.store.update_person((await k.me())["id"], face=None)
        return await mine()

    # ---- medicine: every answer here comes from the controller ----
    @app.post("/api/dose")
    async def dose(b: Dose):
        p = await k.me()
        if any(not p["flags"] >> bit & 1 for bit in k.gaps):  # the kiosk may add a refusal of its own, but never a yes
            raise Refused("PROFILE_GAP")
        words: list[object] = ["REQ", p["id"], b.med, b.answered, b.yes, b.pin]
        if b.approver is not None and b.approver_pin:
            words += [b.approver, b.approver_pin]
        await k.ask(*words)
        return {"waiting": True}

    @app.post("/api/dose/cancel")
    async def cancel():
        await k.ask("CANCEL")
        return {}

    @app.post("/api/taken")
    async def taken(b: Taken):
        p = await k.me()
        await k.ask("TAKEN", p["id"], b.pin, b.med, b.units, int(b.hours_ago * 3600))
        return await mine()

    # ---- vitals ----
    @app.post("/api/measure/{kind}")
    async def measure(kind: str):
        if kind not in ("bp", "temp"):
            raise HTTPException(404)
        p = await k.me()
        if not config.sends(kind):
            raise HTTPException(409, "This one doesn't send its reading. Please type it in.")
        if k.measuring:
            raise HTTPException(409, "It's already measuring.")
        k.measuring = True
        try:
            if config.demo:
                r = await vitals.measure_demo(kind, k.demo_high)
            else:
                r = await vitals.measure_ble(kind, config.bp_address if kind == "bp" else config.temp_address)
        except Exception as e:
            log.warning("measuring failed: %s", type(e).__name__)
            raise HTTPException(502, "No reading came through. Check the batteries and the fit, then try again.") from None
        finally:
            k.measuring = False
            k.seen = time.monotonic()
        if k.person != p["id"]:  # they left while it measured
            raise HTTPException(401, "Sign in first.")
        return keep(p, r)

    @app.post("/api/typed/{kind}")
    async def typed(kind: str, b: Typed):
        p = await k.me()
        try:
            if kind == "bp" and b.sys is not None and b.dia is not None:
                r = vitals.typed_bp(b.sys, b.dia, b.pulse)
            elif kind == "temp" and b.f is not None:
                r = vitals.typed_temp(b.f)
            else:
                raise HTTPException(422, "A number is missing.")
        except ValueError as e:
            raise HTTPException(422, str(e)) from None
        return keep(p, r)

    def keep(p: dict, r: dict) -> dict:
        r = vitals.stamp(r)
        k.last_reading = r
        if p["save_vitals"]:
            k.store.add_vital(p["id"], r)
        return {**r, "advice": vitals.explain(r, p["age"]), "saved": p["save_vitals"]}

    # ---- the assistant ----
    @app.post("/api/ask")
    async def ask(b: Ask):
        danger = emergency.spot(b.text)  # checked here, before the AI and with no network
        if danger:
            return {"emergency": danger, "reply": "This could be an emergency.", "highlight": "none", "screen": "emergency", "sent": None}
        p = await k.me()
        if p["group"] != "adult" or not p["ask_ai"]:
            raise HTTPException(403, "Turn on the assistant first.")
        if not k.assistant:
            return {**ai.OFFLINE, "sent": None}
        r, reading = k.last_reading, None
        if b.share_reading and r:
            reading = f"{r['sys']}/{r['dia']} mmHg, pulse {r['pulse']}" if r["kind"] == "bp" else f"{r['f']} degrees F, {'forehead' if config.sends('temp') else 'by mouth'}"
        a = await asyncio.to_thread(k.assistant.ask, b.text, reading, b.spot)
        return {**a, "sent": ai.message(b.text, reading, b.spot)}

    @app.post("/api/listen")
    async def hear(request: Request):
        body = await request.body()
        if not k.listener or len(body) > 2_000_000:
            raise HTTPException(400, "I couldn't hear that.")
        return {"text": await asyncio.to_thread(k.listener.text, body)}

    # ---- MyChart ----
    @app.post("/api/mychart/start")
    async def chart_start():
        await k.me()
        if not k.mychart:
            raise HTTPException(503, "MyChart isn't set up yet.")
        try:
            return {"url": await asyncio.to_thread(k.mychart.start)}
        except Exception:
            raise HTTPException(502, "MyChart isn't answering.") from None

    @app.get("/mychart/callback")
    async def chart_back(code: str = "", state: str = ""):
        if k.person is not None and k.mychart and code:
            k.seen = time.monotonic()
            try:
                await asyncio.to_thread(k.mychart.finish, code, state)
            except Exception as e:
                log.warning("MyChart sign-in failed: %s", type(e).__name__)
        await k.tell({"type": "mychart"})
        return RedirectResponse("/closer.html", 303)

    @app.get("/api/mychart")
    async def chart():
        await k.me()
        if not k.mychart or not k.mychart.connected:
            return {"connected": False}
        try:
            record = await asyncio.to_thread(k.mychart.summary)
            k.gaps = record["check"]
            return {"connected": True, **record}
        except Exception:
            raise HTTPException(502, "MyChart isn't answering.") from None

    @app.post("/api/mychart/leave")
    async def chart_leave():
        if k.mychart:
            k.mychart.drop()
        return {}

    if config.demo:
        @app.get("/demo/mychart")
        async def fake_chart():
            return HTMLResponse((WEB / "demo-mychart.html").read_text(encoding="utf-8"))

        @app.post("/api/demo/{action}")
        async def hands(action: str, arg: str = ""):
            simple = {"button": "button", "take": "take", "open": "door 1", "close": "door 0", "later": "skip 14400", "tomorrow": "skip 86400", "hand": "hand 1"}
            if action in simple:
                k.link.hands(simple[action])
            elif action == "break" and arg in ("jam", "nodrop", "two", "beam", "none"):
                k.link.hands(f"break {arg}")
            elif action == "high":
                k.demo_high = arg == "1"
            else:
                raise HTTPException(404)
            return {}

    # ---- service: the controller itself refuses all of these unless the locked door is open ----
    @app.get("/api/service")
    async def service():
        await k.open_door()
        return {"people": list((await k.people()).values()), "address": k.store.data["address"], "time": int(time.time())}

    @app.post("/api/service/person")
    async def set_person(b: PersonIn):
        await k.ask("PERSON", b.person, b.born, b.flags, b.doctor_ok, int(b.adult))
        if b.pin:
            await k.ask("PIN", b.person, b.pin)
        k.store.update_person(b.person, name=b.name.strip())
        return await service()

    @app.post("/api/service/stock")
    async def set_stock(b: Stock):
        await k.ask("STOCK", b.med, b.count, b.expires)
        return {}

    @app.post("/api/service/clear")
    async def clear():
        await k.ask("CLEAR")
        return {}

    @app.post("/api/service/time")
    async def set_time():
        await k.ask("TIME", int(time.time()))
        return {}

    @app.post("/api/service/address")
    async def set_address(request: Request):
        await k.open_door()
        with k.store._lock:
            k.store.data["address"] = str((await request.json()).get("address", ""))[:200]
            k.store.save()
        return {}

    # ---- video calls ----
    @app.post("/api/call/start")
    async def call_start():
        await k.me()
        code = k.calls.new()
        base = f"https://{config.call_host}:8443" if config.call_host else "http://localhost:%d" % config.port if config.demo else ""
        if not base:
            raise HTTPException(503, "Video calls need a certificate for your home network first. See README.md.")
        return {"code": code, "url": f"{base}/call"}

    @app.post("/api/call/end")
    async def call_end():
        await k.calls.end()
        return {}

    k.calls.add_routes(app, WEB, visitor=config.demo)
    app.mount("/", StaticFiles(directory=WEB), name="web")
    return app
