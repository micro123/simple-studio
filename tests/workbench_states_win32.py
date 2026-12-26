"""Inspect workbench states and keyboard menu focus at the current Windows DPI."""

import ctypes
import os
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as k
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)


def exercise(root, original, theme):
    with launch(
        out / f"{theme}.log",
        [exe, "--verbose", "--project", root, "--entry", "Main.gui"]
        + (["--light"] if theme == "light" else []),
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def shot(label):
            time.sleep(0.3)
            im = capture(v)
            im.save(out / f"{theme}-{label}.png")
            return im

        def ptr(x, y, msg=k.WM_MOUSEMOVE, b=0):
            win32gui.PostMessage(
                v.window, msg, b, round(x * v.scale) | (round(y * v.scale) << 16)
            )

        def color(frame, x, y):
            return frame.getpixel((round(x * v.scale), round(y * v.scale)))

        def delta(a, b, rect):
            return (
                ImageChops.difference(a, b)
                .crop(tuple(round(x * v.scale) for x in rect))
                .getbbox()
            )

        def key_row(label, rect):
            opened = shot(label)
            v.press(k.VK_DOWN)
            down = shot(label + "-down")
            box = delta(opened, down, rect)
            assert box and abs(box[3] - box[1] - 28 * v.scale) <= 1, (label, box)
            v.press(k.VK_ESCAPE)
            time.sleep(0.2)

        normal = shot("normal")
        if not os.getenv("STUDIO_ISOLATED_DESKTOP"):
            prev = win32api.GetCursorPos()
            try:
                win32gui.SetWindowPos(
                    v.window,
                    k.HWND_TOPMOST,
                    0,
                    0,
                    0,
                    0,
                    k.SWP_NOMOVE | k.SWP_NOSIZE | k.SWP_NOACTIVATE,
                )
                point = win32gui.ClientToScreen(
                    v.window, (round(274 * v.scale), round(72 * v.scale))
                )
                assert win32gui.WindowFromPoint(point) == v.window
                win32api.SetCursorPos((point[0] + round(170 * v.scale), point[1]))
                time.sleep(0.15)
                win32api.SetCursorPos(point)
                assert win32api.GetCursorPos() == point
                hover = shot("hover")
                assert (
                    win32gui.WindowFromPoint(point) == v.window
                    and win32api.GetCursorPos() == point
                )
                assert color(hover, 261, 72) == (
                    (49, 58, 76) if theme == "dark" else (226, 233, 246)
                )
            finally:
                win32api.SetCursorPos(prev)
                win32gui.SetWindowPos(
                    v.window,
                    k.HWND_NOTOPMOST,
                    0,
                    0,
                    0,
                    0,
                    k.SWP_NOMOVE | k.SWP_NOSIZE | k.SWP_NOACTIVATE,
                )
        ptr(274, 72)
        ptr(274, 72, k.WM_LBUTTONDOWN, 1)
        pressed = shot("press")
        assert color(pressed, 261, 72) == (
            (53, 73, 105) if theme == "dark" else (206, 222, 251)
        )
        changed = delta(normal, pressed, (240, 53, 300, 91))
        assert changed and abs(changed[3] - changed[1] - 28 * v.scale) <= 1
        assert not delta(normal, pressed, (304, 55, 1074, 89))
        ptr(274, 72, k.WM_LBUTTONUP)
        wait("mode=canvas")
        ptr(550, 74)
        selected = shot("selected")
        assert (
            color(selected, 261, 72)
            == color(normal, 350, 72)
            == color(selected, 11, 329)
        )
        assert color(selected, 350, 72) == color(normal, 261, 72)
        v.click(232, 115)
        dropdown = shot("dropdown")
        assert delta(selected, dropdown, (70, 145, 247, 359))
        v.press(k.VK_ESCAPE)
        time.sleep(0.2)
        v.click(315, 72)
        wait("mode=split")
        shot("split")
        v.click(110, 178)
        wait("design=2 ")
        tree = shot("tree")
        assert color(tree, 76, 178) == color(normal, 350, 72)
        ptr(110, 178, k.WM_RBUTTONDOWN, 2)
        ptr(110, 178, k.WM_RBUTTONUP)
        key_row("context", (111, 179, 348, 522))
        v.click(93, 72)
        key_row("file", (69, 86, 365, 433))
        v.command("save")
        time.sleep(0.2)
        assert (root / "Main.gui").read_bytes() == original
        v.close()
        assert p.wait(6) == 0


with tempfile.TemporaryDirectory(dir=out) as temp:
    root = Path(temp)
    original = (
        Path(__file__).resolve().parents[1] / "examples/selection/Main.gui"
    ).read_bytes()
    (root / "Main.gui").write_bytes(original)
    for theme in ("dark", "light"):
        exercise(root, original, theme)
print(
    "Workbench states passed, physical hover:",
    not bool(os.getenv("STUDIO_ISOLATED_DESKTOP")),
)
