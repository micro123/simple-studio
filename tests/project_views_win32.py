"""Check canvas, split and code views against the same document history."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_properties_win32 import check_row_alignment

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
original = (
    Path(__file__).resolve().parents[1] / "examples/selection/Main.gui"
).read_bytes()
with tempfile.TemporaryDirectory(dir=exe.parent) as temp:
    root = Path(temp)
    page = root / "Main.gui"
    for light in (False, True):
        page.write_bytes(original)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if light:
            args.append("--light")
        with launch(root / "views.log", args) as (process, wait):
            wait("file=Main.gui")
            v = View(process, "Simple Studio - Project")
            time.sleep(0.3)
            theme = "light" if light else "dark"

            def shot(name):
                time.sleep(0.38)
                frame = capture(v)
                frame.save(exe.parent / f"views-{theme}-{name}.png")
                return [
                    frame.getpixel((round(11 * v.scale), round(y * v.scale)))
                    for y in (85, 146, 207, 268, 330)
                ]

            initial = shot("source")
            v.click(274, 72)
            wait("mode=canvas")
            time.sleep(0.3)
            canvas = shot("canvas")
            v.click(232, 115)
            shot("tools")
            for index, label in enumerate(
                ("Button", "FlyoutButton", "HyperlinkButton")
            ):
                center = 289 + index * 28
                cells = [("icon", 99, 124, center), (label, 126, 235, center)]
                if index == 0:
                    cells.append(("check", 73, 97, center))
                check_row_alignment(v, cells, max_spread_px=1)
            v.press(key.VK_ESCAPE)
            time.sleep(0.3)
            v.click(1039, 690)
            wait("640 × 123 dp")
            time.sleep(0.3)
            v.click(385, 168)
            wait("160 × 40 dp")
            time.sleep(0.25)
            for msg, x, y in [
                (key.WM_MOUSEMOVE, 500, 188),
                (key.WM_LBUTTONDOWN, 500, 188),
                (key.WM_MOUSEMOVE, 540, 208),
                (key.WM_LBUTTONUP, 540, 208),
            ]:
                win32gui.PostMessage(
                    v.window,
                    msg,
                    int(msg != key.WM_LBUTTONUP),
                    round(x * v.scale) | (round(y * v.scale) << 16),
                )
                time.sleep(0.12)
            wait("200 × 60 dp")
            v.click(315, 72)
            wait("Button  Apply")
            wait("mode=split")
            time.sleep(0.3)
            split = shot("split")
            check_row_alignment(
                v,
                [
                    ("HorizontalAlignment", 771, 830, 569),
                    ("Stretch", 891, 960, 569),
                    ("Chevron", 1020, 1038, 569),
                ],
            )
            v.click(274, 72)
            wait("mode=canvas")
            again = shot("again")
            v.click(27, 207)
            wait("mode=split")
            restored = shot("restored")
            v.click(356, 72)
            wait("panel=Button.Text")
            time.sleep(0.3)
            source = shot("code")
            # Project, outline, properties, problems (a command), design.
            off, on = canvas[3:]
            assert off != on
            assert initial == [on, on, off, off, off]
            assert canvas == again == [off, off, off, off, on]
            assert split == restored == [on, on, on, off, on]
            assert source == [on, on, on, off, off]
            v.command("save")
            wait("已保存")
            content = page.read_bytes()
            assert all(
                token in content
                for token in [b"Width: 200;", b"Height: 60;", b"Gap: 11;"]
            )
            for _ in range(2):
                time.sleep(0.3)
                v.command("undo")
            time.sleep(0.4)
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == original
            v.close()
            assert process.wait(5) == 0
print("Canvas size, spacing, split selection and shared undo passed in both themes")
