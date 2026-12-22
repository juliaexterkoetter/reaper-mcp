"""Prepare and start a disposable portable REAPER for the opt-in real-host tests.

Never point this at a personal installation: it writes REAPER settings and scripts.
"""

import argparse
import asyncio
import ctypes
import os
import re
import subprocess
import sys
import time
from pathlib import Path

from reaper_mcp.bridge.client import BridgeClient
from reaper_mcp.bridge.errors import BridgeError
from reaper_mcp.install.manager import install

ROOT = Path(__file__).resolve().parents[1]
SETTINGS = """[REAPER]
verchk=0
undomaxmem=64
[audioconfig]
mode={mode}
"""
PROJECT = """<REAPER_PROJECT 0.1 "7.80/x64" 1
  TEMPO {tempo} 4 4
  SAMPLERATE 48000 1 0
  <TRACK
    NAME {track}
  >
>
"""


def prepare(folder: Path, extension: Path, audio_mode: int) -> None:
    if not (folder / "reaper.exe").is_file() or (folder / "reaper.ini").exists():
        raise SystemExit("Expected a freshly extracted portable REAPER without settings")
    (folder / "reaper.ini").write_text(SETTINGS.format(mode=audio_mode))
    for name in ("Scripts", "driver", "projects", "FXChains", "TrackTemplates"):
        (folder / name).mkdir(exist_ok=True)
    (folder / "Scripts" / "__startup.lua").write_bytes(
        (ROOT / "tests" / "e2e" / "host" / "__startup.lua").read_bytes()
    )
    for name, tempo, track in (("first", 120, "Voice"), ("second", 90, "Keys"), ("third", 60, "X")):
        (folder / "projects" / f"{name}.rpp").write_text(PROJECT.format(tempo=tempo, track=track))
    install(folder, folder, extension)


def windows(pid: int) -> list[str]:
    """Titles and texts of the visible windows, to diagnose a blocking dialog."""
    if sys.platform != "win32":
        return []
    user32 = ctypes.windll.user32
    found: list[str] = []
    callback_type = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)

    def text(handle: int) -> str:
        buffer = ctypes.create_unicode_buffer(300)
        user32.GetWindowTextW(ctypes.c_void_p(handle), buffer, 300)
        return buffer.value

    def visit(handle: int, _: int) -> bool:
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(ctypes.c_void_p(handle), ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(ctypes.c_void_p(handle)):
            children: list[str] = []

            def child(item: int, _: int) -> bool:
                if value := text(item):
                    number = user32.GetDlgCtrlID(ctypes.c_void_p(item))
                    children.append(f"{number}={value[:60]}")
                return len(children) < 40

            user32.EnumChildWindows(ctypes.c_void_p(handle), callback_type(child), None)
            found.append(f"{text(handle)!r}: {children}")
        return True

    user32.EnumWindows(callback_type(visit), None)
    return found


def close_startup_notices(pid: int) -> None:
    """Answer No or close for the known first-run windows. The licensing reminder is left alone."""
    if sys.platform != "win32":
        return
    user32 = ctypes.windll.user32
    find = user32.FindWindowExW
    find.restype = ctypes.c_void_p

    def send(title: str, message: int, value: int) -> None:
        if dialog := find(None, None, "#32770", title):
            user32.PostMessageW(ctypes.c_void_p(dialog), message, value, 0)

    if any("You have not yet selected an audio device" in entry for entry in windows(pid)):
        send("REAPER", 0x0111, 7)  # WM_COMMAND, IDNO
    send("Portable installation", 0x0111, 7)  # Do not scan system plugin folders
    for title in ("REAPER New Version Notification", "Error opening devices"):
        send(title, 0x0010, 0)  # WM_CLOSE


def explain_missing_bridge(folder: Path) -> None:
    """The extension refuses to load when one requested host function is absent."""
    personal = Path(os.environ.get("APPDATA", folder)) / "REAPER"
    print("Portable files:", sorted(p.name for p in folder.iterdir()))
    print("Personal files:", sorted(p.name for p in personal.glob("*")))
    print("Private files:", [p.name for p in (folder / "ReaperMCP").glob("*")])
    header = (ROOT / "reaper-extension" / "include" / "api.hpp").read_text()
    host = (folder / "reaper.exe").read_bytes()
    names = re.findall(r"REAPERAPI_WANT_(\w+)", header)
    print("Names absent from reaper.exe:", [n for n in names if n.encode() + b"\0" not in host])
    if sys.platform == "win32":
        try:
            ctypes.WinDLL(str(folder / "UserPlugins" / "reaper_mcp.dll"))
            print("The extension DLL loads")
        except OSError as error:
            print("The extension DLL does not load:", error)


def start(folder: Path) -> None:
    command = [str(folder / "reaper.exe"), "-cfgfile", str(folder / "reaper.ini")]
    command += ["-newinst", "-nosplash", "-ignoreerrors"]
    process = subprocess.Popen([*command, str(folder / "projects" / "first.rpp")], cwd=folder)
    (folder / "driver" / "pid").write_text(str(process.pid))
    client = BridgeClient(folder)
    limit = time.monotonic() + 45
    while time.monotonic() < limit:
        if process.poll() is not None:
            raise SystemExit(f"REAPER exited early with code {process.returncode}")
        try:
            info = asyncio.run(client.call("bridge.info"))
            print("Bridge ready:", info["reaper_version"], info["extension_version"])
            break
        except BridgeError as error:
            last = error
            close_startup_notices(process.pid)
            time.sleep(1)
    else:
        print("\n".join(windows(process.pid)))
        explain_missing_bridge(folder)
        raise SystemExit(f"The bridge did not answer: {last}")
    for _ in range(8):
        close_startup_notices(process.pid)
        time.sleep(1)
    print("\n".join(windows(process.pid)))


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["prepare", "start", "windows"])
    parser.add_argument("folder", type=Path)
    parser.add_argument("--extension", type=Path)
    parser.add_argument("--audio-mode", type=int, default=4)
    args = parser.parse_args()
    folder = args.folder.resolve()
    os.environ["REAPER_MCP_RESOURCE"] = str(folder)
    if args.action == "prepare":
        if args.extension is None:
            parser.error("prepare needs --extension")
        prepare(folder, args.extension, args.audio_mode)
    elif args.action == "start":
        start(folder)
    else:
        print("\n".join(windows(int((folder / "driver" / "pid").read_text()))))


if __name__ == "__main__":
    main()
