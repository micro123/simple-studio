"""Exercise real tree row routing after folding, with dark and light palettes."""

import ctypes
import json
import os
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio, output = (Path(p).resolve() for p in sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
example = (
    Path(__file__).resolve().parents[1] / "examples/counter/Main.gui"
).read_bytes()
with tempfile.TemporaryDirectory(dir=output) as temp:
    root = Path(temp)
    (root / "Main.gui").write_bytes(
        example.replace(b"Count {", b"CountWithALongDescriptiveName {")
    )
    (root / "Main.preview.json").write_bytes(
        (
            Path(__file__).resolve().parents[1] / "examples/counter/Main.preview.json"
        ).read_bytes()
    )
    for theme in ("dark", "light"):
        workspace = root / f"{theme}.workspace"
        os.environ["XDG_STATE_HOME"] = str(root / "state")
        args = [
            studio,
            "--workspace",
            workspace,
            "--project",
            root,
            "--entry",
            "Main.gui",
            "--verbose",
        ]
        if theme == "light":
            args.append("--light")
        with launch(output / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.4)
            v.click(137, 230)
            wait("design=4 ")
            v.press(key.VK_LEFT)
            wait("控件树    6 行")
            v.press(key.VK_DOWN)
            wait("design=6 ")
            time.sleep(0.25)
            capture(v).save(output / f"{theme}-fold.png")
            v.click(84, 231)
            wait("控件树    7 行")
            v.click(137, 259)
            wait("design=5 ")
            v.press(key.VK_LEFT)
            wait("design=4 ")
            v.press(key.VK_RIGHT)
            wait("design=5 ")
            time.sleep(0.3)
            if not os.getenv("STUDIO_ISOLATED_DESKTOP"):
                old = win32api.GetCursorPos()
                try:
                    win32gui.ShowWindow(v.window, key.SW_SHOW)
                    win32gui.SetWindowPos(
                        v.window,
                        key.HWND_TOPMOST,
                        0,
                        0,
                        0,
                        0,
                        key.SWP_NOMOVE | key.SWP_NOSIZE,
                    )
                    win32api.SetCursorPos(
                        win32gui.ClientToScreen(
                            v.window, (round(140 * v.scale), round(205 * v.scale))
                        )
                    )
                    time.sleep(0.55)
                    capture(v).save(output / f"{theme}-tip.png")
                finally:
                    win32api.SetCursorPos(old)
            v.click(84, 231)
            wait("控件树    6 行")
            v.close()
            assert p.wait(6) == 0
        assert json.loads(workspace.read_bytes())["views"]["Main.gui"]["folded"]
        with launch(
            output / f"{theme}-restore.log",
            [studio, "--workspace", workspace, "--verbose"],
        ) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.35)
            v.click(27, 330)
            wait("design=")
            time.sleep(0.35)
            v.click(137, 259)
            wait("design=6 ")
            v.close()
            assert p.wait(6) == 0
print("Tree fold, keyboard, pointer and selection passed")
