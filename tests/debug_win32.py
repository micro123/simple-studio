"""Drive the real project center, debugger worker and script editor."""

import ctypes
import os
import sys
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
root = Path(__file__).resolve().parents[1]
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
os.environ.update(
    STUDIO_BUILD=str(build),
    STUDIO_PYTHON=str(python),
    STUDIO_ROOT=str(root / "examples/ledger"),
    STUDIO_PAGE="Main.gui",
    STUDIO_TOOLS=str(root / "tools"),
    PYTHONHOME=str(python.parent),
    PYTHONUTF8="1",
    PATH=str(python.parent) + os.pathsep + str(build) + os.pathsep + os.environ["PATH"],
)
log = build / "m22.log"
with launch(log, [host, root / "ui/project", "--renderer", "software"]) as (p, wait):
    time.sleep(1.4)
    assert p.poll() is None, log.read_text(encoding="utf8")
    v = View(p, "Simple Studio - Projects")

    def shot(name):
        time.sleep(0.9)
        im = capture(v)
        im.resize((im.width // 2, im.height // 2)).save(build / f"m22-{name}.png")

    def query(text):
        v.click(553, 173)
        time.sleep(0.3)
        v.press(key.VK_END)
        for _ in range(26):
            v.press(key.VK_BACK)
        for c in text:
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.5)

    assert not win32gui.FindWindow(None, "Studio Script - ledger.py"), (
        "Close the ledger editor before starting this test"
    )
    source = (root / "examples/ledger/ledger.py").read_text(encoding="utf8")
    add = source.count("\n", 0, source.index("key = str(self.next_id)")) + 1
    edit = source.count("\n", 0, source.index("name, amount = self.records[key]")) + 1
    query(f"add {add}")
    shot("start")
    v.click(665, 294)
    shot("break")
    v.click(739, 294)
    shot("step")
    v.click(822, 294)
    shot("end")
    v.click(899, 250)
    time.sleep(0.4)
    query(f'edit {edit} ["missing"]')
    v.click(665, 294)
    shot("errorbreak")
    v.click(822, 294)
    shot("exception")
    v.click(435, 41)
    time.sleep(0.9)
    hwnd = win32gui.FindWindow(None, "Studio Script - ledger.py")
    assert hwnd
    from types import SimpleNamespace

    im = capture(SimpleNamespace(window=hwnd))
    im.resize((im.width // 2, im.height // 2)).save(build / "m22-editor.png")
    win32gui.PostMessage(hwnd, key.WM_CLOSE, 0, 0)
    v.close()
    assert p.wait(6) == 0
