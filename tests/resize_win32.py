"""Exercise real Win32 edge dragging. Run on an idle desktop with the pointer free."""

import ctypes
import statistics
import sys
import time
from pathlib import Path

import win32api
import win32con as key
import win32gui

from project_navigation_win32 import View, launch


def drag(hwnd):
    win32gui.SetWindowPos(
        hwnd, key.HWND_TOPMOST, 40, 40, 1650, 1080, key.SWP_NOACTIVATE
    )
    time.sleep(0.55)
    _, _, right, bottom = win32gui.GetWindowRect(hwnd)
    samples, sizes = [], set()
    old = win32api.GetCursorPos()
    try:
        win32api.SetCursorPos((right - 3, bottom - 3))
        time.sleep(0.1)
        win32api.mouse_event(key.MOUSEEVENTF_LEFTDOWN, 0, 0)
        time.sleep(0.15)
        for i in range(60):
            delta = abs(15 - i % 30) * 12
            start = time.perf_counter()
            win32api.SetCursorPos((right - 3 + delta, bottom - 3 + delta))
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
    assert max(sizes) - min(sizes) >= 150, sizes
    print(
        f"{len(sizes)} widths, UI round trip (ms) median {statistics.median(samples):.2f}"
        f" p95 {sorted(samples)[56]:.2f} max {max(samples):.2f}"
    )


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    root = Path(__file__).resolve().parents[1] / "examples/counter"
    for path in sys.argv[1:]:
        exe = Path(path).resolve()
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        with launch(exe.parent / "resize.log", args) as (process, wait):
            wait("file=Main.gui")
            view = View(process, "Simple Studio - Project")
            print(exe.parent.name, "panel hidden")
            drag(view.window)
            view.press(key.VK_F9)
            wait("panels=POI")
            print(exe.parent.name, "panel visible")
            drag(view.window)
            view.close()
            assert process.wait(5) == 0
