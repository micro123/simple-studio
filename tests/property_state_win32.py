"""Verify shared property table settings on an isolated Studio desktop."""

import ctypes
import json
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
fixture = (
    Path(__file__).resolve().parents[1] / "examples/selection/Main.gui"
).read_bytes()


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as temp:
        root = Path(temp)
        page = root / "Main.gui"
        width = b"160.25" if theme == "light" else b"160"
        original = fixture.replace(b"Width: 160;", b"Width: " + width + b";")
        page.write_bytes(original)
        workspace = root / "session"
        args = [exe, "--workspace", workspace, "--verbose"]
        first = [*args, "--project", root, "--entry", "Main.gui"]
        if theme == "light":
            first.append("--light")

        def shot(name):
            time.sleep(0.32)
            capture(v).save(out / f"{theme}-{name}.png")

        def select(restored=False):
            wait("file=Main.gui")
            view = View(proc, "Simple Studio - Project")
            time.sleep(0.35)
            view.click(27, 330)
            if not restored:
                wait("design=1 ")
                time.sleep(0.35)
                view.click(110, 178)
            wait("design=2 ")
            time.sleep(0.35)
            return view

        with launch(out / f"{theme}.log", first) as (proc, wait):
            v = select()
            shot("before")
            for msg, x in [
                (key.WM_MOUSEMOVE, 884),
                (key.WM_LBUTTONDOWN, 884),
                (key.WM_MOUSEMOVE, 915),
                (key.WM_LBUTTONUP, 915),
            ]:
                win32gui.PostMessage(
                    v.window,
                    msg,
                    0 if msg == key.WM_LBUTTONUP else 1,
                    round(x * v.scale) | (round(584 * v.scale) << 16),
                )
                time.sleep(0.15)
                if x == 915 and msg == key.WM_MOUSEMOVE:
                    shot("dragging")
            shot("drag")
            v.click(26, 429)
            wait("命令面板")
            for text in ("选区属性", "收藏属性"):
                time.sleep(0.25)
                type_text(v, text)
                wait(f"palette_bytes={len(text.encode())} selected=1")
                time.sleep(0.2)
                v.press(key.VK_RETURN)
            wait("已更新收藏")
            time.sleep(0.35)
            v.click(802, 556)
            shot("folded")
            v.close()
            assert proc.wait(6) == 0
        state = json.loads(workspace.read_bytes())
        assert state["collapsed_properties"] == ["本地"]
        assert state["favorite_properties"] == ["FontSize"]
        assert 0.51 < state["property_name_ratio"] < 0.55
        with launch(out / f"{theme}-restore.log", args) as (proc, wait):
            v = select(True)
            shot("restored")
            v.click(958, 458)
            type_text(v, "Width")
            shot("filter")
            v.press(key.VK_F6)
            time.sleep(0.25)
            for i, action in enumerate((key.VK_UP, key.VK_UP, key.VK_DOWN)):
                v.press(action)
                shot(f"step-{i}")
            assert page.read_bytes() == original
            v.press(key.VK_RETURN)
            wait("dirty=1")
            if theme == "dark":
                wait("161 × 40 dp")
            time.sleep(0.3)
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == original.replace(
                b"Width: 160", b"Width: 161"
            ), page.read_bytes()
            v.command("undo")
            wait("dirty=1")
            time.sleep(0.4)
            v.command("save")
            wait("已保存")
            v.close()
            assert proc.wait(6) == 0
        assert page.read_bytes() == original
        restored = json.loads(workspace.read_bytes())
        for name in (
            "collapsed_properties",
            "favorite_properties",
            "property_name_ratio",
        ):
            assert restored[name] == state[name]


for theme in ("dark", "light"):
    exercise(theme)
print(
    "Both themes passed property table restore, filtered editing, numeric steps and undo"
)
