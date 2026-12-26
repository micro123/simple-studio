"""Exercise regex replacement in the real workbench."""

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
root = Path(__file__).resolve().parents[1]
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
tmp = tempfile.TemporaryDirectory(dir=build)
project = shutil.copytree(root / "examples/ledger", Path(tmp.name) / "ledger")
os.environ.update(
    XDG_STATE_HOME=tmp.name,
    STUDIO_BUTTON="@replace",
    STUDIO_BUILD=str(build),
    STUDIO_PYTHON=str(python),
    STUDIO_ROOT=str(project),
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

    page = project / "Main.gui"
    before = page.read_bytes()
    for x, text in [(405, "(FontSize: )23"), (751, r"\g<1>26")]:
        v.click(x, 335)
        time.sleep(0.25)
        for c in text:
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.6)
    v.click(855, 380)
    shot("replace")
    v.click(882, 575)
    time.sleep(0.7)
    assert b"FontSize: 26" in page.read_bytes()
    v.click(773, 575)
    time.sleep(0.55)
    assert before == page.read_bytes()
    v.close()
    assert p.wait(6) == 0
tmp.cleanup()
