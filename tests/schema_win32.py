"""Edit model descriptors and generate controls in the real workbench."""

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

    profile = project / "Main.preview.json"
    before = profile.read_bytes()
    for x, text in [(426, "customer"), (760, "示例")]:
        v.click(x, 335)
        time.sleep(0.25)
        for c in text:
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.5)
    time.sleep(0.4)
    v.click(405, 380)
    shot("model")
    v.click(882, 575)
    time.sleep(0.55)
    shot("applied")

    assert json.loads(profile.read_bytes())["resources"]["script.customer"] == "示例"
    v.click(773, 575)
    time.sleep(0.55)
    assert before == profile.read_bytes()
    v.close()
    assert p.wait(6) == 0

with launch(
    log,
    [
        build / "simple-studio.exe",
        "--project",
        project,
        "--entry",
        "Main.gui",
        "--verbose",
    ],
) as (p, wait):
    wait("file=Main.gui")
    v = View(p, "Simple Studio - Project")
    page = project / "Main.gui"
    original = page.read_bytes()
    for term, token in [
        ("生成输入 amount", b"script.save(arg0)"),
        ("生成按钮 add", b"script.add()"),
    ]:
        time.sleep(0.5)
        v.click(26, 601)
        wait("设计数据")
        time.sleep(0.4)
        for c in term:
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.3)
        v.press(key.VK_RETURN)
        wait("dirty=1")
        time.sleep(0.5)
        capture(v).save(build / "generated.png")
        v.command("save")
        wait("已保存")
        assert page.read_bytes().count(token) > original.count(token)
        v.command("undo")
        time.sleep(0.6)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == original
        v.press(key.VK_F5)
        time.sleep(0.5)
    v.close()
    assert p.wait(5) == 0
tmp.cleanup()
