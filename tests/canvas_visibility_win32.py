"""Check canvas-only locking, hiding and persistence on an isolated desktop."""

import ctypes
import json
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

    def action(label, message):
        time.sleep(0.35)
        v.click(26, 429)
        wait("命令面板")
        choose("选区属性")
        wait("选区属性    ·")
        choose(label)
        wait(message)
        time.sleep(0.5)

    def color(x, y):
        return (
            capture(v).convert("RGB").getpixel((round(x * v.scale), round(y * v.scale)))
        )

    with launch(out / f"{theme}.log", first) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.35)
        v.click(274, 72)
        wait("640 × 360 dp")
        shot("initial")
        blue = color(456, 229)
        green = color(564, 301)
        assert blue[2] > 180 and green[1] > 110, (blue, green)
        v.click(456, 229)
        wait("Panel  A")
        action("锁定画布选区", "画布已锁定")
        shot("locked")
        # The initial root highlight tints all three panels.
        blue = color(456, 229)
        green = color(564, 301)
        assert blue == (41, 113, 204) and green == (25, 132, 97), (blue, green)
        v.click(564, 301)
        wait("Panel  B")
        time.sleep(0.35)
        v.click(456, 229)
        time.sleep(0.3)
        action("隐藏画布选区", "画布已隐藏")
        shot("masked")
        assert color(456, 229) == blue
        assert color(564, 301) == color(640, 301) != green
        v.close()
        assert proc.wait(6) == 0
    saved = json.loads(state.read_bytes())["views"]["Main.gui"]
    assert saved["canvas_locked"] == ["Main/Canvas:Root/Panel:A"], saved
    assert saved["canvas_hidden"] == ["Main/Canvas:Root/Panel:B"], saved
    assert page.read_bytes() == source
    with launch(out / f"{theme}-restore.log", args) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(274, 72)
        wait("画布交互已停用")
        shot("restored")
        assert color(564, 301) == color(640, 301) != green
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
        wait("Panel  C")
        wait("multi=1 ")
        shot("box")
        action("恢复全部画布交互", "画布已恢复")
        shot("clear")
        assert color(564, 301) == green
        v.click(456, 229)
        wait("Panel  A")
        v.close()
        assert proc.wait(6) == 0
    saved = json.loads(state.read_bytes())["views"]["Main.gui"]
    assert not saved["canvas_locked"] and not saved["canvas_hidden"]
    assert page.read_bytes() == source


for theme in ("dark", "light"):
    with tempfile.TemporaryDirectory(dir=out) as temp:
        exercise(Path(temp), theme)
print(
    "Canvas lock, hide, box selection, restore and unchanged source passed in both themes"
)
