"""Navigate filtered editors during replacement and after source transactions."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from PIL import Image, ImageChops
from project_navigation_win32 import View, capture, ctrl, keyboard_modifier, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
original = (
    (Path(__file__).resolve().parents[1] / "examples/selection/Main.gui")
    .read_bytes()
    .replace(b"Height: 40;", b"Height: 40; MaxHeight: 70; MaxWidth: 200;", 1)
)


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as temp:
        root = Path(temp)
        page = root / "Main.gui"
        page.write_bytes(original)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (proc, wait):
            wait("file=Main.gui")
            v = View(proc, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.35)
                capture(v).save(out / f"{theme}-{name}.png")

            def move(modifier):
                with keyboard_modifier(v, modifier):
                    v.press(key.VK_F6)
                    time.sleep(0.2)

            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1")
            time.sleep(0.3)
            v.click(110, 178)
            wait("design=2")
            time.sleep(0.35)
            v.click(958, 458)
            type_text(v, "Max")
            v.press(key.VK_F6)
            shot("first")
            ctrl(v, "A")
            type_text(v, "bad")
            move(key.VK_CONTROL)
            shot("error")
            wait("请先修正当前属性")
            # Category and both row labels must stay in place, including the row below the error.
            area = tuple(round(x * v.scale) for x in (758, 496, 865, 585))
            labels = [
                Image.open(out / f"{theme}-{name}.png").convert("RGB").crop(area)
                for name in ("first", "error")
            ]
            assert ImageChops.difference(*labels).getbbox() is None
            assert page.read_bytes() == original
            ctrl(v, "A")
            type_text(v, "75")
            move(key.VK_CONTROL)
            wait("panel=MaxWidth")
            shot("second")
            ctrl(v, "A")
            type_text(v, "210")
            move(key.VK_SHIFT)
            wait("panel=MaxHeight")
            shot("back")
            v.command("save")
            wait("已保存")
            expected = original.replace(b"MaxHeight: 70", b"MaxHeight: 75")
            assert page.read_bytes() == expected.replace(
                b"MaxWidth: 200", b"MaxWidth: 210"
            ), page.read_bytes()
            for content in (expected, original):
                v.command("undo")
                wait("dirty=1")
                time.sleep(0.4)
                v.command("save")
                wait("已保存")
                assert page.read_bytes() == content, page.read_bytes()
            v.close()
            assert proc.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print(
    "Both themes passed filtered focus, rejection, keyboard traversal and independent undo"
)
