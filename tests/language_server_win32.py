"""Check completion from an unsaved draft and definition in a second project file."""

import ctypes
import os
import sys
import tempfile
import time
from pathlib import Path
from types import SimpleNamespace

import win32api
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build = Path(sys.argv[1]).resolve()
exe = build / "studio-script-editor.exe"


def ctrl(view, letter):
    win32gui.SetForegroundWindow(view.window)
    win32api.keybd_event(key.VK_CONTROL, 0, 0, 0)
    try:
        time.sleep(0.1)
        View.press(view, ord(letter))
        time.sleep(0.15)
    finally:
        win32api.keybd_event(key.VK_CONTROL, 0, key.KEYEVENTF_KEYUP, 0)


def exercise(ext, module, definition, before, after):
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        project = Path(tmp)
        page = project / ("sample." + ext)
        header = project / module
        title = "Studio Script - " + module
        assert not win32gui.FindWindow(None, title)
        header.write_text(definition, encoding="utf8")
        page.write_text(before + after, encoding="utf8")
        os.environ.update(
            STUDIO_ROOT=tmp,
            STUDIO_PYTHON=sys.argv[2],
            STUDIO_TOOLS=str(Path(__file__).resolve().parents[1] / "tools"),
        )
        with launch(build / "service.log", [exe, page, str(len(before.encode()))]) as (
            p,
            _,
        ):
            time.sleep(1)
            v = View(p, "Studio Script - " + page.name)
            for c in "ampl":
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            time.sleep(0.25)
            ctrl(v, "J")
            time.sleep(2.2)
            capture(v).save(build / f"service-{ext}-completion.png")
            ctrl(v, "S")
            time.sleep(0.4)
            assert page.read_text(encoding="utf8") == before + "amplitude" + after, (
                page.read_bytes()
            )
            v.press(key.VK_LEFT)
            time.sleep(0.2)
            v.press(key.VK_F12)
            for _ in range(60):
                hwnd = win32gui.FindWindow(None, title)
                if hwnd:
                    break
                time.sleep(0.1)
            capture(v).save(build / f"service-{ext}-jump.png")
            assert hwnd
            try:
                time.sleep(0.6)
                target = SimpleNamespace(window=hwnd)
                capture(target).save(build / f"service-{ext}-definition.png")
                win32gui.PostMessage(hwnd, key.WM_CHAR, ord("_"), 1)
                time.sleep(0.3)
                ctrl(target, "S")
                time.sleep(0.35)
                offset = definition.rindex("amplitude")
                assert (
                    header.read_text(encoding="utf8")
                    == definition[:offset] + "_" + definition[offset:]
                ), header.read_bytes()
            finally:
                win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)
            v.close()
            assert p.wait(5) == 0


if not any(
    os.environ.get(k) for k in ("STUDIO_CLANGD", "STUDIO_PYRIGHT", "STUDIO_LUA_LS")
):
    sys.exit("Configure at least one language server")
if os.environ.get("STUDIO_CLANGD"):
    exercise(
        "cpp",
        "scale.hpp",
        "struct Clock { int amplitude; };\nstruct Scale { /*量*/ int amplitude; int amount; };\n",
        '#include "scale.hpp"\nint value(Scale s) { /*量*/ return s.',
        "; }\n",
    )
if os.environ.get("STUDIO_PYRIGHT"):
    exercise("py", "scale.py", "amplitude = 1\n", "import scale as s\nvalue = s.", "\n")
if os.environ.get("STUDIO_LUA_LS"):
    exercise(
        "lua",
        "scale.lua",
        "return { amplitude = 1 }\n",
        'local s = require("scale")\nlocal value = s.',
        "\n",
    )
