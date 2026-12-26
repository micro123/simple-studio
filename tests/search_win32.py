"""Project search and history on a real desktop."""

import ctypes
import sys
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[1] / "examples/project"

with launch(
    exe.parent / "search.log",
    [exe, "--project", root, "--entry", "Main.gui", "--verbose"],
) as (p, wait):
    wait("file=Main.gui")
    v = View(p, "Simple Studio - Project")
    time.sleep(0.4)
    v.click(26, 429)
    wait("命令面板")
    for term, expected in [("项目查找", "项目查找"), ("FontSize", "file=Parts.gui")]:
        time.sleep(0.4)
        for c in term:
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.4)
        capture(v).save(exe.parent / "search.png")
        v.press(key.VK_RETURN)
        wait(expected)
    time.sleep(0.4)
    capture(v).save(exe.parent / "search-result.png")
    v.command("back")
    wait("file=Main.gui")
    v.close()
    assert p.wait(6) == 0
