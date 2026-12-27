"""Verify event and binding edits using an isolated Lua application."""

import ctypes
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
host = Path(sys.argv[2]).resolve()
os.environ["PATH"] = str(exe.parent) + os.pathsep + os.environ["PATH"]
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    root = Path(tmp)
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter",
        root,
        dirs_exist_ok=True,
    )
    page = root / "Main.gui"
    page.write_bytes(
        page.read_bytes()
        .replace(b"on Click { script.increment() }", b"")
        .replace(b"Text: script.count;", b'Text: "0";')
    )
    with launch(
        root / "studio.log",
        [exe, "--project", root, "--entry", "Main.gui", "--verbose", "--light"],
    ) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        time.sleep(0.3)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.35)
        v.click(102, 234)
        wait("Button  Increment")
        time.sleep(0.3)
        v.click(1001, 427)
        wait("事件    ·    Increment")
        time.sleep(0.3)
        v.press(key.VK_DOWN)
        time.sleep(0.35)

        v.press(key.VK_RETURN)
        wait("dirty=1")
        time.sleep(0.35)
        v.click(102, 202)
        wait("TextBlock  Count")
        time.sleep(0.35)
        v.click(943, 456)
        for ch in "Text":
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)
        time.sleep(0.35)
        v.click(951, 428)
        wait("数据绑定    ·    Count.Text")
        time.sleep(0.3)
        for ch in "script.count":
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)
        time.sleep(0.35)
        wait("palette_bytes=12 selected=1")
        capture(v).save(exe.parent / "binding-query.png")
        v.press(key.VK_RETURN)
        time.sleep(0.5)
        wait("panel=Text   ·   只读 绑定")
        v.command("save")
        wait("已保存")
        saved = page.read_text()
        assert (
            "on Click { script.increment() }" in saved
            and "Text: script.count;" in saved
        )
        v.close()
        assert process.wait(6) == 0
    with launch(root / "host.log", [host, root, "--renderer", "software"]) as (
        process,
        wait,
    ):
        time.sleep(1.5)
        v = View(process, "Studio Counter")
        region = tuple(round(v.scale * x) for x in (22, 62, 64, 103))
        before = capture(v).crop(region)
        v.click(177, 147)
        time.sleep(0.45)
        after = capture(v).crop(region)
        assert ImageChops.difference(before, after).convert("RGB").getbbox()
        v.close()
        assert process.wait(6) == 0
print("Studio binding and event verified in the live Lua application")
