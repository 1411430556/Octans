"""Opt-in Windows x64 smoke test. Run on an unlocked desktop with Octans closed.

python tests/tray_memory.py <connected device id from octans-cli --json>
Uses the real tray, device settings and backend, with a temporary profile.
"""
import argparse
import ctypes as ct
from ctypes import wintypes as win
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


user = ct.WinDLL("user32", use_last_error=True)
kernel = ct.WinDLL("kernel32", use_last_error=True)
MIB = 1024 * 1024
POLL_SECONDS = 30


def window(process, name):
    hwnd = user.FindWindowW("Octans" + name + "Wnd", None)
    pid = win.DWORD()
    if hwnd and user.GetWindowThreadProcessId(hwnd, ct.byref(pid)) and pid.value == process.pid:
        return hwnd
    return 0


def wait_for(process, name, opened=True):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline and process.poll() is None:
        hwnd = window(process, name)
        if bool(hwnd) == opened:
            return hwnd
        time.sleep(0.05)
    raise RuntimeError(f"{name} did not {'open' if opened else 'close'}")


def post(hwnd, message, wparam=0, lparam=0):
    if not user.PostMessageW(hwnd, message, wparam, lparam):
        raise ct.WinError(ct.get_last_error())


def sample(process, phase):
    if process.poll() is not None:
        raise RuntimeError("Octans exited early")
    # Count non-shared resident pages. PrivateUsage includes nonresident memory.
    pages = (ct.c_size_t * 65536)()
    handle = win.HANDLE(int(process._handle))
    if not kernel.K32QueryWorkingSet(handle, pages, ct.sizeof(pages)):
        raise ct.WinError(ct.get_last_error())
    private = sum(1 for entry in pages[1:pages[0]+1] if not entry & 0x100) / 256
    counters = (ct.c_size_t * 10)()  # PROCESS_MEMORY_COUNTERS_EX on x64
    counters[0] = ct.sizeof(counters)
    if not kernel.K32GetProcessMemoryInfo(handle, counters, ct.sizeof(counters)):
        raise ct.WinError(ct.get_last_error())
    print(f"{phase:10} private {private:.2f} MiB   total {counters[2]/MIB:.2f} MiB"
          f"   commit {counters[9]/MIB:.2f} MiB", flush=True)
    return private


def visit_settings(process, after_panel=False):
    host = wait_for(process, "UiHost")
    if after_panel:
        # Enter settings before the preceding panel's idle delay expires.
        panel = wait_for(process, "Flyout")
        post(host, 0x800C, -1, -1)  # Show panel at the tray
        time.sleep(1)
        if not user.IsWindowVisible(panel):
            raise RuntimeError("Panel did not open")
        post(host, 0x800D)  # Hide panel
        deadline = time.monotonic() + 2
        while user.IsWindowVisible(panel):
            if time.monotonic() >= deadline:
                raise RuntimeError("Panel did not hide")
            time.sleep(0.02)
        hidden_at = time.monotonic()

    # Shell v4 context-menu notification on the first pinned icon.
    post(host, 0x800A, 0, (10 << 16) | 0x7B)
    menu = wait_for(process, "AppleMenu")
    time.sleep(0.35)
    rect = win.RECT()
    if (not user.GetClientRect(menu, ct.byref(rect)) or not rect.right or
            abs(rect.bottom / rect.right - 457/252) > 0.02):
        raise RuntimeError("Expected the pinned device menu. Check the device ID and menu layout.")
    # Settings is centered 103 DIPs above the bottom of the 457 DIP device menu.
    point = (round(rect.bottom * 354/457) << 16) | (rect.right // 2)
    post(menu, 0x201, 1, point)
    post(menu, 0x202, 0, point)
    dialog = wait_for(process, "Settings")
    time.sleep(0.25)
    visible = sample(process, "settings")
    if after_panel:
        if time.monotonic() - hidden_at >= 1.2:
            raise RuntimeError("Missed the panel-to-settings transition")
        time.sleep(1.3)
        if not user.IsWindowVisible(dialog):
            raise RuntimeError("Settings closed during sampling")
        # A full working-set trim removes nearly all resident pages at once.
        if sample(process, "still open") < visible / 4:
            raise SystemExit("Working set collapsed while settings were visible")
    post(dialog, 0x100, 27)  # Escape
    wait_for(process, "Settings", False)
    if window(process, "AppleMenu"):
        post(menu, 0x100, 27)
        wait_for(process, "AppleMenu", False)


def run(process):
    wait_for(process, "AppCtrl")
    time.sleep(6)
    sample(process, "startup")
    for cycle in range(3):
        visit_settings(process, after_panel=cycle == 0)
        time.sleep(3)
        sample(process, "closed")
    # Sample across two scheduled intervals. The release executable does not
    # expose poll completion, so this checks residency, not device liveness.
    for interval in (1, 2):
        time.sleep(POLL_SECONDS - 4)
        idle = []
        for _ in range(5):
            time.sleep(1)
            idle.append(sample(process, f"idle {interval}"))
        if statistics.median(idle) >= 5:
            raise SystemExit(f"Idle private working set reached 5 MiB in interval {interval}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device_id")
    parser.add_argument("--exe", type=Path, default=Path("build/Octans.exe"))
    args = parser.parse_args()
    if ct.sizeof(ct.c_void_p) != 8 or user.FindWindowW("OctansAppCtrlWnd", None):
        raise SystemExit("Requires 64-bit Python and no running Octans instance")
    with tempfile.TemporaryDirectory() as profile:
        config = Path(profile) / "Octans/config.ini"
        config.parent.mkdir()
        config.write_text(f"[General]\nAutostartInitialized=1\nPollIntervalSeconds={POLL_SECONDS}\n"
                          f"[UI]\nAutoCheckUpdates=0\nPinnedIds={args.device_id}\n", encoding="utf-16")
        with subprocess.Popen([args.exe.resolve(), "--silent", "--smoke", "120000"],
                              env=dict(os.environ, APPDATA=profile)) as app:
            try:
                run(app)
            finally:
                ctrl = window(app, "AppCtrl")
                if ctrl:
                    post(ctrl, 0x10)  # WM_CLOSE
