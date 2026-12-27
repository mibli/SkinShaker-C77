import argparse
import asyncio
import fcntl
import logging
import os
import signal
from pathlib import Path
from .config import load_config
from .controller import Controller
from .modules.osd import OSD
from .modules.keypad import Keypad
from .modules.terminal import terminal
from .ipc import socket_client

async def main(args):
    cfg = load_config(args.config)
    osd = OSD(cfg['osd']) if cfg.get('osd', {}).get('enabled', False) and not args.no_osd else None
    pad_cfg = cfg.get('keypad', {})
    keypad = Keypad(pad_cfg) if pad_cfg.get('enabled') and not args.no_keypad else None
    controller = Controller(cfg, osd, keypad)
    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGTERM, signal.SIGINT):
        loop.add_signal_handler(sig, stop.set)
    runtime = Path(os.environ['XDG_RUNTIME_DIR']) / 'obs-control'
    runtime.mkdir(mode=0o700, exist_ok=True)
    runtime.chmod(0o700)
    lockfile = (runtime / 'controller.lock').open('a')
    try:
        fcntl.flock(lockfile, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        lockfile.close()
        raise SystemExit('Another obs-control instance is already running')
    sock = runtime / 'control.sock'
    sock.unlink(missing_ok=True)
    server = await asyncio.start_unix_server(
        lambda r, w: socket_client(controller, r, w), path=str(sock), limit=4096)
    sock.chmod(0o600)
    tasks = [asyncio.create_task(controller.run()), asyncio.create_task(stop.wait())]
    if keypad:
        tasks.append(asyncio.create_task(keypad.lights()))
        if keypad.codes:
            tasks.append(asyncio.create_task(keypad.inputs(controller)))
    if args.interactive:
        tasks.append(asyncio.create_task(terminal(controller)))
    try:
        done, _ = await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
        for task in done:
            task.result()
    finally:
        server.close()
        await server.wait_closed()
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
        sock.unlink(missing_ok=True)
        lockfile.close()

APP_DIR = Path(__file__).resolve().parents[1]


def initialize(directory):
    """Create missing per-user files without changing existing settings."""
    example = APP_DIR / 'config.yaml'
    if not example.is_file():
        example = APP_DIR.parents[1] / 'share/obs-control/config.yaml'
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    for name, contents in [('config.yaml', example.read_bytes()),
                           ('credentials.env', b"# OBS_PASSWORD='replace me'\n")]:
        path = directory / name
        try:
            fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        except FileExistsError:
            print(f'Keeping {path}')
            continue
        with os.fdopen(fd, 'wb') as output:
            output.write(contents)
        print(f'Created {path}')


def cli():
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(levelname)s %(message)s')
    parser = argparse.ArgumentParser()
    directory = Path.home() / '.config/obs-control'
    parser.add_argument('--version', action='version',
                        version='obs-control ' + (APP_DIR / 'VERSION').read_text().strip())
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--init', action='store_true', help='create missing user settings and exit')
    mode.add_argument('--config', default=str(directory / 'config.yaml'))
    parser.add_argument('--interactive', action='store_true')
    parser.add_argument('--no-osd', action='store_true')
    parser.add_argument('--no-keypad', action='store_true')
    args = parser.parse_args()
    if args.init:
        initialize(directory)
        return
    asyncio.run(main(args))
