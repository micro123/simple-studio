"""Exercise instance edits, event forwarding and component extraction."""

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
    part = root / "Action.gui"
    part.write_text(
        'component Action(label: "Next") { Button { Text: label; Height: 40; on Click { emit Chosen() } } }'
    )
    assets = root / "assets.json"
    manifest = json.loads(assets.read_bytes())
    manifest["files"].append({"source": "Action.gui", "path": "Action.gui"})
    assets.write_text(json.dumps(manifest))
    initial = page.read_text()
    page.write_text(
        'import "Action.gui";\n'
        + initial[: initial.index("        Button Increment")]
        + """        Action First { }
        Action Second { }
    }
}
"""
    )

    def shot(v, name):
        time.sleep(0.5)
        image = capture(v)
        image.resize((image.width // 2, image.height // 2)).save(
            exe.parent / f"m21-{name}.png"
        )

    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose", "--light"]
    log = root / "studio.log"
    with launch(log, args) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        time.sleep(0.35)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.5)
        v.click(102, 232)
        shot(v, "component")
        v.click(1001, 427)
        shot(v, "events")
        v.press(key.VK_RETURN)
        shot(v, "changed")
        wait("已配置事件")
        v.command("undo")
        wait("dirty=0")
        time.sleep(0.4)
        v.command("redo")
        wait("dirty=1")
        time.sleep(0.4)
        v.click(102, 232)
        time.sleep(0.35)
        v.click(808, 145)
        time.sleep(0.3)
        v.press(key.VK_END)
        for _ in range(6):
            v.press(key.VK_BACK)
        for c in '"Add"':
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        time.sleep(0.3)
        v.click(1043, 145)
        shot(v, "property")
        v.command("save")
        wait("已保存")
        saved = page.read_text()

        assert (
            'label: "Add"' in saved
            and "on Chosen { script.increment() }" in saved
            and "Action Second { }" in saved
        )
        v.close()
        assert process.wait(6) == 0
    with launch(log, args) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.4)
        v.click(102, 232)
        wait('覆盖 "Add"')
        time.sleep(0.35)
        v.click(686, 111)
        wait("file=Action.gui")
        shot(v, "definition")
        v.close()
        assert process.wait(6) == 0
    with launch(log, args[:-1]) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.5)
        v.click(100, 175)
        time.sleep(0.4)
        v.click(1040, 112)
        shot(v, "extract")
        wait("预览变更")
        v.click(1040, 112)
        wait("3 个文件")
        time.sleep(0.4)
        v.command("undo")
        wait("2 个文件")
        assert not (root / "NewPart.gui").exists()
        assert json.loads(assets.read_bytes()) == manifest
        time.sleep(0.4)
        v.command("redo")
        wait("3 个文件")
        time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert (root / "NewPart.gui").is_file()
        assert {"path": "NewPart.gui", "source": "NewPart.gui"} in json.loads(
            assets.read_bytes()
        )["files"]
        assert 'import "NewPart.gui"' in page.read_text()
        v.close()
        assert process.wait(6) == 0
    with launch(root / "host.log", [host, root, "--renderer", "software"]) as (
        process,
        wait,
    ):
        time.sleep(1.5)

        v = View(process, "Studio Counter")
        region = tuple(round(v.scale * x) for x in (22, 62, 64, 103))
        shot(v, "host")
        before = capture(v).crop(region)
        v.click(177, 194)
        time.sleep(0.35)
        assert not ImageChops.difference(before, capture(v).crop(region)).getbbox()
        v.click(177, 147)
        time.sleep(0.45)
        shot(v, "increment")
        after = capture(v).crop(region)
        assert ImageChops.difference(before, after).convert("RGB").getbbox()
        v.close()
        assert process.wait(6) == 0
