"""Check live GUI and resource updates in an independent Windows preview."""

import ctypes
import json
import sys
import tempfile
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_preview_win32 import preview_window

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
log = exe.parent / "live.log"
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    root = Path(tmp)
    page = root / "Main.gui"
    page.write_text(
        'component Main { Panel Root { Flex: 1; Foreground: "#ffffff"; Background: resource("paper"); Padding: 16; TextBlock Label { Text: "Live preview"; } } }'
    )
    cfg = dict(width=440, height=260, resources={"paper": "#174347"})
    profile = root / "Main.preview.json"

    def write():
        stage = root / "next.json"
        stage.write_text(json.dumps(cfg))
        stage.replace(profile)

    write()
    with launch(log, [exe, "--project", root, "--entry", "Main.gui", "--verbose"]) as (
        p,
        wait,
    ):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        v.press(key.VK_F7)
        wait("预览已显示")
        hwnd, pid = preview_window(log)

        def check(name, color):
            time.sleep(0.35)
            assert preview_window(log) == (hwnd, pid)
            im = capture(SimpleNamespace(window=hwnd))
            im.save(exe.parent / f"live-{name}.png")
            assert im.getpixel((im.width // 2, im.height // 10)) == color

        check("before", (23, 67, 71))
        profile.write_text("{")
        wait("保留画面 v1")
        check("invalid", (23, 67, 71))
        cfg["resources"]["paper"] = "#343068"
        write()
        wait("已重新挂载")
        check("after", (52, 48, 104))
        win32gui.SetForegroundWindow(v.window)
        time.sleep(0.4)
        capture(v).save(exe.parent / "live-work.png")
        v.click(500, 220)
        time.sleep(0.2)
        v.press(key.VK_HOME)
        win32gui.PostMessage(v.window, key.WM_CHAR, 32, 1)
        wait("已保留控件")
        check("retained", (52, 48, 104))
        v.command("undo")
        wait("已保留控件")
        cfg["width"] = 500
        write()
        wait("预览已显示    Main  500")
        assert preview_window(log)[1] != pid
        v.close()
        assert p.wait(6) == 0
