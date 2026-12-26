import ctypes
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    root = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/project", Path(tmp) / "project"
    )
    page = root / "Main.gui"
    original = page.read_bytes()
    for y, title, query, token in [
        (515, "项目组件", "插入", b"Heading"),
        (558, "控件库", "TextBlock", b"TextBlock"),
    ]:
        with launch(
            exe.parent / "library.log",
            [exe, "--project", root, "--entry", "Main.gui", "--verbose"],
        ) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.5)
            v.click(26, y)
            time.sleep(0.75)
            capture(v).save(exe.parent / f"library-{y}.png")
            wait(title)
            for c in query:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            time.sleep(0.4)
            v.press(key.VK_RETURN)
            wait("dirty=1")
            time.sleep(0.6)
            v.command("save")
            wait("已保存")
            assert page.read_bytes().count(token) > original.count(token)
            v.command("undo")
            time.sleep(0.5)
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == original
            v.close()
            assert p.wait(6) == 0
