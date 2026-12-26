"""Check Studio's Windows 11 corner request and inspect the composed frame on a solid backdrop."""

import ctypes
import sys
import tempfile
import time
import tkinter as tk
from ctypes import wintypes
from pathlib import Path

import win32api
import win32con as key
import win32gui
from PIL import ImageGrab
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio, output = (Path(arg).resolve() for arg in sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
project = Path(__file__).resolve().parents[1] / "examples/counter"
dwm = ctypes.windll.dwmapi


def attribute(hwnd, code, value):
    assert (
        dwm.DwmGetWindowAttribute(hwnd, code, ctypes.byref(value), ctypes.sizeof(value))
        == 0
    )
    return value


with tempfile.TemporaryDirectory(dir=output) as temp:
    for theme in ("dark", "light"):
        args = [
            studio,
            "--workspace",
            Path(temp) / theme,
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--verbose",
        ]
        if theme == "light":
            args.append("--light")
        with launch(output / f"{theme}.log", args) as (process, wait):
            wait("file=Main.gui")
            view = View(process, "Simple Studio - Project")
            hwnd = view.window
            x, y, right, bottom = win32gui.GetWindowRect(hwnd)
            width, height = right - x, bottom - y
            left, top, r, b = win32api.GetMonitorInfo(
                win32api.MonitorFromPoint((0, 0))
            )["Work"]
            x, y = (left + r - width) // 2, (top + b - height) // 2
            assert x > left and y > top, "Desktop must fit the restored Studio window"
            backdrop = tk.Tk()
            backdrop.overrideredirect(True)
            backdrop.attributes("-topmost", True)
            backdrop.configure(bg="#00ff80")
            backdrop.geometry(f"{width + 24}x{height + 24}+{x - 12}+{y - 12}")
            backdrop.update()
            win32gui.SetWindowPos(
                hwnd, key.HWND_TOPMOST, x, y, width, height, key.SWP_SHOWWINDOW
            )
            for state, command in [
                ("normal", key.SW_SHOWNORMAL),
                ("max", key.SW_MAXIMIZE),
                ("restored", key.SW_RESTORE),
            ]:
                win32gui.ShowWindow(hwnd, command)
                backdrop.update()
                time.sleep(0.65)
                assert bool(ctypes.windll.user32.IsZoomed(hwnd)) == (state == "max")
                # DWMWA_WINDOW_CORNER_PREFERENCE and DWMWCP_ROUND
                assert attribute(hwnd, 33, wintypes.DWORD()).value == 2
                frame = attribute(hwnd, 9, wintypes.RECT())
                bounds = frame.left, frame.top, frame.right, frame.bottom
                if state == "max":
                    # Exclude the taskbar outside the visible work area.
                    bounds = (
                        max(left, frame.left),
                        max(top, frame.top),
                        min(r, frame.right),
                        min(b, frame.bottom),
                    )
                print(theme, state, bounds)
                shot = ImageGrab.grab(bbox=bounds, all_screens=True)
                shot.save(output / f"{theme}-{state}.png")
                for cx in (0, shot.width - 1):
                    for cy in (0, shot.height - 1):
                        red, green, blue = shot.getpixel((cx, cy))
                        through_corner = green - max(red, blue) > 50
                        assert through_corner == (state != "max"), (
                            theme,
                            state,
                            cx,
                            cy,
                            red,
                            green,
                            blue,
                        )
                if state == "normal":
                    original = bounds
                elif state == "restored":
                    assert bounds == original
            backdrop.destroy()
            view.close()
            assert process.wait(timeout=5) == 0
