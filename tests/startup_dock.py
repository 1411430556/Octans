"""Run with Octans closed, a visible bottom taskbar and room near its middle.

python -B tests/startup_dock.py <connected device id from octans-cli --json>
Reproduce the non-silent launch after an update with saved display preferences.
"""
import argparse
import ctypes as ct
from ctypes import wintypes as win
import os
from pathlib import Path
import subprocess
import tempfile
import time

from tray_memory import post, user, wait_for, window


def bounds(hwnd):
    rect = win.RECT()
    if not user.GetWindowRect(hwnd, ct.byref(rect)):
        raise ct.WinError(ct.get_last_error())
    return rect


def check_position(app):
    panel = wait_for(app, "Flyout")
    # Allow the startup scan, completion overlay and docking animation to finish.
    time.sleep(3)
    deadline = time.monotonic() + 10
    stable = 0
    error = "No visible taskbar capsule. Check the device ID and available space."
    while time.monotonic() < deadline and app.poll() is None:
        widget = user.FindWindowW("OctansTaskbarBattery", None)
        pid = win.DWORD()
        if not user.IsWindowVisible(panel):
            raise AssertionError("Startup panel closed")
        if (user.IsWindowVisible(widget) and user.GetWindowThreadProcessId(widget, ct.byref(pid))
                and pid.value == app.pid):
            bar = bounds(user.FindWindowW("Shell_TrayWnd", None))
            flyout, capsule = bounds(panel), bounds(widget)
            dx = (flyout.left + flyout.right - capsule.left - capsule.right) / 2
            dy = flyout.bottom - bar.top
            error = f"Panel offset from capsule and taskbar: {dx}, {dy} px"
            stable = stable + 1 if abs(dx) <= 1 and dy == 0 else 0
            if stable >= 5:
                return
        else:
            stable = 0
        time.sleep(0.1)
    raise AssertionError(error)


def check_launch(exe, device_id, mode, override):
    with tempfile.TemporaryDirectory() as profile:
        config = Path(profile) / "Octans/config.ini"
        config.parent.mkdir()
        prefs = ("[General]\nAutostartInitialized=1\n[UI]\nAutoCheckUpdates=0\n"
                 f"PinnedIds={device_id}\nDisplayMode={mode}\nCapsuleAnchor=1\nCapsulePosition=660000\n")
        if override:
            prefs += f"[DeviceDisplay]\n{device_id}=1,1,0,0,1,0,1,100,100,0,0,\n"
        config.write_text(prefs, encoding="utf-16")
        with subprocess.Popen([exe, "--smoke", "20000"], cwd=profile,
                              env=dict(os.environ, APPDATA=profile)) as app:
            try:
                check_position(app)
            finally:
                ctrl = window(app, "AppCtrl")
                if ctrl:
                    post(ctrl, 0x10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device_id")
    parser.add_argument("--exe", type=Path, default=Path("build/Octans.exe"))
    args = parser.parse_args()
    if ct.sizeof(ct.c_void_p) != 8 or user.FindWindowW("OctansAppCtrlWnd", None):
        raise SystemExit("Requires 64-bit Python and no running Octans instance")
    user.SetProcessDpiAwarenessContext(ct.c_void_p(-4))
    for mode, override in [(0, True), (2, False), (1, False)]:
        check_launch(args.exe.resolve(), args.device_id, mode, override)
        print(f"PASS DisplayMode={mode}, device override={override}")
