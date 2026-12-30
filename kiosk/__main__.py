import argparse
import asyncio
import tempfile
from pathlib import Path

import uvicorn

from .app import WEB, create_app
from .calls import visitor_app
from .config import Config


async def main() -> None:
    a = argparse.ArgumentParser(prog="python -m kiosk")
    a.add_argument("--demo", action="store_true", help="run with no hardware, no accounts and made-up people")
    a.add_argument("--port", type=int, default=8080)
    a.add_argument("--full", action="store_true", help="with --demo: the full-size kiosk, with eight medicines and Bluetooth monitors")
    args = a.parse_args()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        config = Config.load(args.demo, Path(tmp) if args.demo else None)
        config.port = args.port
        if args.demo and args.full:
            config.lanes, config.tubes, config.demo_bluetooth = 8, 6, True
        app = create_app(config)
        servers = [uvicorn.Server(uvicorn.Config(app, host="127.0.0.1", port=args.port, log_level="warning"))]
        if config.call_host and config.call_cert and not args.demo:
            servers.append(uvicorn.Server(uvicorn.Config(visitor_app(app.state.kiosk.calls, WEB), host="0.0.0.0", port=8443, log_level="warning",
                                                         ssl_certfile=config.call_cert, ssl_keyfile=config.call_key)))
        print(f"Open http://localhost:{args.port}" + ("  (demo: PINs are Sam 2468, Riley 1357, Kit 1111, Grandma Jo 9753)" if args.demo else ""))
        await asyncio.gather(*(s.serve() for s in servers))


asyncio.run(main())
