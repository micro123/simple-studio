"""Exercise Studio's actual right-click and keyboard launch on an isolated desktop."""

import ctypes
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, keyboard_modifier, launch
from project_selection_win32 import type_text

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
    XDG_CONFIG_HOME=str(out / "config"),
    STUDIO_AGENT_CONFIG="",
)


def shot(view, name, anchor=None):
    time.sleep(0.25)
    image = capture(view)
    image.save(out / (name + ".png"))
    if anchor:
        # The dark menu starts here, over a light or blue canvas.
        x, y = anchor

        def blue(dx, dy):
            return image.getpixel(
                (round((x + dx) * view.scale), round((y + dy) * view.scale))
            )[2]

        assert blue(10, 10) < 100 and blue(-5, 12) > 150 and blue(70, -5) > 150, name


def until(test):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if test():
            return
        time.sleep(0.04)
    raise AssertionError("timeout")


def windows():
    found = []

    def read(hwnd, _):
        title = win32gui.GetWindowText(hwnd)
        if "Studio 助手" in title and win32gui.IsWindowVisible(hwnd):
            found.append(hwnd)

    win32gui.EnumWindows(read, None)
    return found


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

        def right_click(x, y, name):
            point = round(x * v.scale) | (round(y * v.scale) << 16)
            for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
                win32gui.PostMessage(
                    v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
                )
            shot(v, name, (x, y) if name in ("counter", "zoom") else None)

        right_click(122, 231, "menu")
        v.click(180, 231 + 18 + 12 * 28)
        wait("检查关联范围后发送问题")

        until(windows)
        (hwnd,) = windows()
        view = SimpleNamespace(window=hwnd)
        (marker,) = (out / "store").rglob("active.json")
        pid = json.loads(marker.read_bytes())["pid"]
        try:
            time.sleep(0.7)
            shot(view, "app")
            right_click(391, 171, "counter")
            wait("design=2 ")
            v.click(446, 188)
            wait("检查关联范围后发送问题")
            time.sleep(1.2)
            shot(view, "counter-question")
            v.click(394, 171)
            time.sleep(0.2)
            with keyboard_modifier(v, key.VK_SHIFT):
                v.press(key.VK_F10)
                time.sleep(0.15)
            shot(v, "keyboard", (351, 184))
            v.click(410, 201)
            wait("检查关联范围后发送问题")
            v.click(437, 113)
            wait("zoom=1.25")
            time.sleep(0.3)
            right_click(511, 277, "zoom")
            wait("design=4 ")
            v.click(560, 294)
            wait("检查关联范围后发送问题")
            time.sleep(1.2)
            shot(view, "zoom-question")
            with (
                keyboard_modifier(v, key.VK_CONTROL),
                keyboard_modifier(v, key.VK_MENU),
            ):
                v.press(ord("H"))
                wait("检查关联范围后发送问题")
            time.sleep(1)
            assert windows() == [hwnd] and json.loads(marker.read_bytes())["pid"] == pid
            v.click(120, 148)
            wait("design=1 ")
            v.click(949, 457)
            type_text(v, "Flex")
            time.sleep(0.45)
            wait("panel=Flex")
            shot(v, "flex-row")
            right_click(796, 517, "property-menu")
            v.click(854, 535)
            wait("检查关联范围后发送问题    Panel Root · Flex")
            time.sleep(1.5)
            shot(view, "flex-question")

            # Return to source without reusing the designer's last property.
            v.click(355, 71)
            wait("panel=Panel.Background")
            time.sleep(0.35)
            v.click(547, 222)
            wait("panel=TextBlock.Text")
            time.sleep(0.35)
            right_click(800, 228, "source-text-menu")
            v.click(854, 246)
            wait("检查关联范围后发送问题    TextBlock Count · Text")
            time.sleep(1.4)
            shot(view, "source-text-question")
            right_click(800, 281, "source-size-menu")
            v.click(854, 299)
            wait("检查关联范围后发送问题    TextBlock Count · FontSize")
            time.sleep(1.3)
            shot(view, "source-size-question")
            v.click(546, 260)
            wait("panel=TextBlock.Text")
            time.sleep(0.35)
            v.click(806, 228)
            with keyboard_modifier(v, key.VK_SHIFT):
                v.press(key.VK_F10)
                time.sleep(0.25)
            shot(v, "source-keyboard")
            v.press(key.VK_DOWN)
            v.press(key.VK_RETURN)
            wait("检查关联范围后发送问题    TextBlock Phase · Text")
            time.sleep(1.3)
            shot(view, "source-phase-question")
            v.close()
            assert p.wait(5) == 0
            until(lambda: not windows())
        finally:
            if win32gui.IsWindow(hwnd):
                win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)
        until(lambda: not marker.exists())


def relaunch():
    # Simulate the Edge launcher handing its command to a different process.
    python = (
        build / "python.exe"
        if root == build
        else Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe"
    )
    project = out / "counter"
    relay = """
import subprocess, sys
from pathlib import Path
import studio_agent
launch = subprocess.Popen
def handoff(cmd, **kwargs):
    child = launch([sys.executable, "-c", "import subprocess,sys; subprocess.Popen(sys.argv[1:])", *cmd], **kwargs)
    assert child.wait(5) == 0
    return child
subprocess.Popen = handoff
studio_agent.run(Path(sys.argv[1]))
"""
    with subprocess.Popen(
        [python, "-B", "-c", relay, project], cwd=root / "tools", env=env
    ) as agent:
        try:
            until(lambda: windows() or agent.poll() is not None)
            assert agent.poll() is None, "Agent exited with the Edge launcher"
            (hwnd,) = windows()
            until(lambda: win32gui.GetWindowText(hwnd) == "counter · Studio 助手")
            win32gui.ShowWindow(hwnd, key.SW_MINIMIZE)
            assert win32gui.IsIconic(hwnd)
            subprocess.run(
                [python, "-B", root / "tools/studio_project.py", "assistant", project],
                env=env,
                check=True,
                timeout=6,
            )
            until(lambda: not win32gui.IsIconic(hwnd))
            assert windows() == [hwnd]
            win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)
            assert agent.wait(6) == 0
        finally:
            if agent.poll() is None:
                agent.terminate()
            for hwnd in windows():
                win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)


if not os.environ.get("STUDIO_ISOLATED_DESKTOP"):
    sys.exit("Run this test through tests/isolated_win32.py")
workbench()
relaunch()
print(
    "Right click, reuse, Edge handoff, restore, independent window and shutdown passed"
)
