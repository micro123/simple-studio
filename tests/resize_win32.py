"""Exercise real Win32 edge dragging. Run on an idle desktop with the pointer free."""

import ctypes
import os
import statistics
import sys
import time
from pathlib import Path

import win32api
import win32con as key
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch


def drag(view, log, splitter=False):
    hwnd = view.window
    win32gui.SetWindowPos(
        hwnd,
        key.HWND_TOPMOST,
        max(40, win32api.GetSystemMetrics(0) - round(1080 * view.scale) - 240),
        40,
        round(1080 * view.scale),
        round(740 * view.scale),
        0,
    )
    time.sleep(0.55)
    _, _, right, bottom = win32gui.GetWindowRect(hwnd)
    if splitter:
        right, bottom = win32gui.ClientToScreen(
            hwnd, (round(742 * view.scale), round(322 * view.scale))
        )
    else:
        right -= 3
        bottom -= 3
    if splitter:
        region = tuple(round(n * view.scale) for n in (735, 190, 970, 390))
        before = capture(view).crop(region)
    assert win32gui.WindowFromPoint((right, bottom)) == hwnd, "Drag point is obscured"
    offset = log.stat().st_size
    samples, sizes = [], set()
    old = win32api.GetCursorPos()
    try:
        win32api.SetCursorPos((right, bottom))
        time.sleep(0.1)
        win32api.mouse_event(key.MOUSEEVENTF_LEFTDOWN, 0, 0)
        time.sleep(0.15)
        for i in range(60):
            delta = (15 - abs(15 - i % 30)) * (8 if splitter else 12)
            if splitter and i >= 45:
                delta = 120
            start = time.perf_counter()
            win32api.SetCursorPos(
                (right + delta, bottom if splitter else bottom + delta)
            )
            win32gui.SendMessageTimeout(
                hwnd, key.WM_NULL, 0, 0, key.SMTO_ABORTIFHUNG, 600
            )
            sizes.add(win32gui.GetWindowRect(hwnd)[2])
            samples.append((time.perf_counter() - start) * 1000)
            time.sleep(0.016)
    finally:
        win32api.mouse_event(key.MOUSEEVENTF_LEFTUP, 0, 0)
        time.sleep(0.1)
        win32api.SetCursorPos(old)
    if not splitter:
        assert max(sizes) - min(sizes) >= 150, sizes
    else:
        assert len(sizes) == 1
        after = capture(view).crop(region)
        assert ImageChops.difference(before, after).convert("RGB").getbbox(), (
            "Dock content did not move"
        )
    frames = [
        list(map(int, line.split()[1:]))
        for line in log.read_bytes()[offset:].splitlines()
        if line.startswith(b"timing ")
    ]
    assert len(frames) >= 8, len(frames)
    print(
        len(frames),
        "frames, P95 ms",
        dict(
            zip(
                ("frame", "setup", "layout", "record", "render", "swap", "accept"),
                [
                    sorted(t)[int(0.95 * (len(t) - 1))] / 1000
                    for t in list(zip(*frames))[4:]
                ],
            )
        ),
    )
    print(
        f"{len(sizes)} widths, UI round trip (ms) median {statistics.median(samples):.2f}"
        f" p95 {sorted(samples)[56]:.2f} max {max(samples):.2f}"
    )


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    root = Path(__file__).resolve().parents[1] / "examples/counter"
    os.environ["STUDIO_FRAME_TIMINGS"] = "1"
    for path in sys.argv[1:]:
        exe = Path(path).resolve()
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        log = exe.parent / "resize.log"
        with launch(log, args) as (process, wait):
            wait("file=Main.gui")
            view = View(process, "Simple Studio - Project")
            print(exe.parent.name, "panel hidden")
            drag(view, log)
            view.press(key.VK_F9)
            wait("panels=POI")
            print(exe.parent.name, "panel visible")
            drag(view, log)
            print("Dock splitter")
            drag(view, log, True)
            view.close()
            assert process.wait(5) == 0
