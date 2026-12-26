"""Check multi-selection geometry and saved canvas views on an isolated desktop."""

import ctypes
import json
import os
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, keyboard_modifier, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
source = b"""component Main {
    Canvas Root {
        Width: 640; Height: 360; // keep
        Panel A { Canvas.X: 100; Canvas.Y: 80; Width: 60; Height: 30; Background: "#2971cc"; }
        Panel B { Canvas.X: 200; Canvas.Y: 145; Width: 80; Height: 40; Background: "#198461"; }
        Panel C { Canvas.X: 420; Canvas.Y: 210; Width: 100; Height: 35; Background: "#ba5822"; }
    }
}"""


def exercise(root, theme):
    page = root / "Main.gui"
    page.write_bytes(source)
    state = root / f"{theme}.workspace"
    args = [exe, "--verbose", "--workspace", state]
    first = [*args, "--project", root, "--entry", "Main.gui"]
    if theme == "light":
        first.append("--light")

    def shot(label):
        time.sleep(0.38)
        capture(v).save(out / f"{theme}-{label}.png")

    def choose(label):
        time.sleep(0.3)
        type_text(v, label)
        wait(f"palette_bytes={len(label.encode())} selected=1")
        time.sleep(0.18)
        v.press(key.VK_RETURN)

    def action(label):
        time.sleep(0.35)
        v.click(26, 429)
        wait("命令面板")
        choose("选区属性")
        wait("选区属性    ·")
        choose(label)
        wait("dirty=1")
        time.sleep(0.4)
        v.command("save")
        wait("已保存")
        return page.read_bytes()

    with launch(out / f"{theme}.log", first) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.35)
        v.click(274, 72)
        wait("640 × 360 dp")
        shot("initial")
        with keyboard_modifier(v, key.VK_MENU):
            for msg, x, y in (
                (key.WM_LBUTTONDOWN, 392, 175),
                (key.WM_MOUSEMOVE, 890, 402),
                (key.WM_LBUTTONUP, 890, 402),
            ):
                win32gui.PostMessage(
                    v.window,
                    msg,
                    int(msg != key.WM_LBUTTONUP),
                    round(x * v.scale) | (round(y * v.scale) << 16),
                )
                time.sleep(0.25)
                if msg == key.WM_MOUSEMOVE:
                    shot("box")
        wait("multi=3 ")
        shot("selected")
        spaced = source.replace(b"Canvas.X: 200", b"Canvas.X: 250")
        assert action("水平等距分布") == spaced, page.read_bytes()
        shot("spaced")
        lined = spaced.replace(b"Canvas.Y: 145", b"Canvas.Y: 80").replace(
            b"Canvas.Y: 210", b"Canvas.Y: 80"
        )
        assert action("顶端对齐") == lined, page.read_bytes()
        shot("aligned")
        v.command("undo")
        wait("dirty=1")
        time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == spaced
        v.command("redo")
        wait("dirty=1")
        time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == lined
        time.sleep(0.35)
        v.click(120, 176)
        time.sleep(0.3)
        with keyboard_modifier(v, key.VK_SHIFT):
            v.click(120, 232)
            wait("multi=3 ")
        time.sleep(0.45)
        v.press(ord("2"))
        wait("zoom=1.")
        shot("zoom")
        v.close()
        assert proc.wait(6) == 0
    view = json.loads(state.read_bytes())["views"]["Main.gui"]
    assert 1.3 < view["canvas_zoom"] < 1.8 and view["canvas_x"] > 0, view
    with launch(out / f"{theme}-restore.log", args) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(274, 72)
        wait("zoom=1.")
        shot("restored")
        v.click(356, 72)
        time.sleep(0.4)
        v.close()
        assert proc.wait(6) == 0
    saved = json.loads(state.read_bytes())["views"]["Main.gui"]
    for k in ("canvas_zoom", "canvas_x", "canvas_y", "anchor", "caret"):
        assert saved[k] == view[k], (saved, view)
    assert page.read_bytes() == lined


with tempfile.TemporaryDirectory(dir=out) as tmp:
    os.environ["XDG_STATE_HOME"] = str(Path(tmp) / "state")
    for theme in ("dark", "light"):
        exercise(Path(tmp), theme)
print(
    "Canvas box selection, alignment, distribution, history and workspace restore passed"
)
