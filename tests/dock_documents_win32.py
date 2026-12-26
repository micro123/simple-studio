"""Move a live document between groups by its tab, then restore the merged group."""

import ctypes
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(arg).resolve() for arg in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)


def exercise(root, theme):
    workspace = root / theme
    os.environ["XDG_STATE_HOME"] = str(root / "state")
    args = [exe, "--workspace", workspace, "--verbose"]
    with launch(
        out / f"{theme}.log",
        args
        + ["--project", root, "--entry", "Main.gui"]
        + (["--light"] if theme == "light" else []),
    ) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")

        def choose(y, query):
            time.sleep(0.35)
            v.click(26, y)
            wait("快速打开" if y == 386 else "命令面板")
            time.sleep(0.23)
            for c in query:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            wait(f"palette_bytes={len(query.encode())} selected=1")
            v.press(key.VK_RETURN)

        choose(386, "counter.py")
        wait("file=counter.py")
        choose(429, "向右拆分")
        wait("文档已拆分")
        time.sleep(0.4)
        capture(v).save(out / f"{theme}-split.png")
        for message, x in [
            (key.WM_MOUSEMOVE, 790),
            (key.WM_LBUTTONDOWN, 790),
            (key.WM_MOUSEMOVE, 780),
            (key.WM_MOUSEMOVE, 539),
            (key.WM_LBUTTONUP, 539),
        ]:
            win32gui.PostMessage(
                v.window,
                message,
                0 if message == key.WM_LBUTTONUP else 1,
                round(x * v.scale) | (round(108 * v.scale) << 16),
            )
            time.sleep(0.2)
            if x == 539 and message == key.WM_MOUSEMOVE:
                capture(v).save(out / f"{theme}-drop.png")
        capture(v).save(out / f"{theme}-merged.png")
        v.close()
        assert proc.wait(6) == 0
    data = json.loads(workspace.read_bytes())
    groups = data["layout"]["hosts"][0]["root"]["children"]
    assert len(groups) == 2
    assert groups[1]["id"] == "editors" and len(groups[1]["panes"]) == 2
    assert groups[1]["active"] == groups[1]["panes"][1]
    with launch(out / f"{theme}-restore.log", args) as (proc, wait):
        wait("file=counter.py")
        wait("tabs=2")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.45)
        capture(v).save(out / f"{theme}-restore.png")
        v.click(635, 108)
        wait("file=Main.gui")
        v.close()
        assert proc.wait(6) == 0


with tempfile.TemporaryDirectory(dir=out) as temp:
    root = Path(temp)
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter",
        root,
        dirs_exist_ok=True,
    )
    for theme in ("dark", "light"):
        exercise(root, theme)
print("Split, cross-group tab drag, merge, restore and tab input passed")
