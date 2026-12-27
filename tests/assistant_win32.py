"""Exercise Studio's actual right-click and keyboard launch on an isolated desktop."""

import ctypes
import json
import os
import shutil
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, keyboard_modifier, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build, out = (Path(s).resolve() for s in sys.argv[1:])
out.mkdir(parents=True)
root = (
    build
    if (build / "simple-app-host.exe").exists()
    else Path(__file__).resolve().parents[1]
)
env = dict(
    os.environ,
    OPENAI_API_KEY="local-fixture",
    OPENAI_MODEL="demo",
    OPENAI_BASE_URL="http://127.0.0.1:1/v1",
    XDG_STATE_HOME=str(out / "store"),
)


def shot(view, name):
    time.sleep(0.25)
    capture(view).save(out / (name + ".png"))


def until(test):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if test():
            return
        time.sleep(0.04)
    raise AssertionError("timeout")


def workbench():
    project = shutil.copytree(root / "examples/counter", out / "counter")
    with launch(
        out / "workbench.log",
        [
            build / "simple-studio.exe",
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--workspace",
            out / "state",
            "--verbose",
        ],
        env=env,
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        time.sleep(0.35)
        v.click(27, 330)
        wait("design=1 ")
        time.sleep(0.4)
        point = round(122 * v.scale) | (round(231 * v.scale) << 16)
        for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
            win32gui.PostMessage(
                v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
            )
        shot(v, "menu")
        v.click(180, 231 + 18 + 12 * 28)
        wait("检查关联范围后发送问题")

        def windows():
            found = []

            def read(hwnd, _):
                title = win32gui.GetWindowText(hwnd)
                if "Studio 助手" in title and win32gui.IsWindowVisible(hwnd):
                    found.append(hwnd)

            win32gui.EnumWindows(read, None)
            return found

        until(windows)
        (hwnd,) = windows()
        view = SimpleNamespace(window=hwnd)
        (marker,) = (out / "store").rglob("active.json")
        pid = json.loads(marker.read_bytes())["pid"]
        try:
            time.sleep(0.7)
            shot(view, "app")
            with (
                keyboard_modifier(v, key.VK_CONTROL),
                keyboard_modifier(v, key.VK_MENU),
            ):
                v.press(ord("H"))
                wait("检查关联范围后发送问题")
            time.sleep(1)
            assert windows() == [hwnd] and json.loads(marker.read_bytes())["pid"] == pid
            v.close()
            assert p.wait(5) == 0 and win32gui.IsWindow(hwnd)
        finally:
            win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)
        until(lambda: not marker.exists())


workbench()
print("Right click, reuse, independent window and shutdown passed")
