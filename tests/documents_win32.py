"""Use one workbench for a mixed project, disk conflicts and workspace restore."""

import ctypes
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time

from PIL import Image
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = map(lambda p: Path(p).resolve(), sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root = Path(tmp)
    os.environ["XDG_STATE_HOME"] = str(root / "state")
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter",
        root,
        dirs_exist_ok=True,
    )
    (root / "labels.po").write_text('msgid "Title"\nmsgstr "Name"\n')
    Image.new("RGB", (124, 64), "#2aa890").save(root / "sample.png")
    for theme in ("dark", "light"):
        workspace = root / f"{theme}.workspace"
        args = [exe, "--verbose", "--workspace", workspace]
        page = root / "counter.py"
        initial = page.read_bytes()
        with launch(
            out / f"{theme}.log",
            args
            + ["--project", root, "--entry", "Main.gui"]
            + (["--light"] if theme == "light" else []),
        ) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def type_text(text):
                for ch in text:
                    win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)

            def choose(text, result, command=False):
                time.sleep(0.25)
                v.click(26, 429 if command else 386)
                wait("命令面板" if command else "快速打开")
                time.sleep(0.2)
                type_text(text)
                wait(f"palette_bytes={len(text.encode())} selected=1")
                v.press(key.VK_RETURN)
                wait(result)
                time.sleep(0.25)

            def shot(name):
                time.sleep(0.3)
                capture(v).save(out / f"{theme}-{name}.png")

            choose("counter.py", "file=counter.py")
            wait("tabs=2")
            shot("python")
            type_text("#")
            wait("dirty=1")
            v.command("undo")
            wait("dirty=0")
            v.command("redo")
            wait("dirty=1")
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == b"#" + initial
            page.write_bytes(initial)
            choose("磁盘差异", "磁盘差异    保留编辑器内容", True)
            shot("diff")
            v.press(key.VK_RETURN)
            wait("range=0-")
            choose("从磁盘重载", "已重载    counter.py", True)
            choose("counter.py", "file=counter.py")
            wait("tabs=2")
            for i, name in enumerate(
                (
                    "counter.lua",
                    "increment.cpp",
                    "app.json",
                    "startup.xml",
                    "labels.po",
                    "sample.png",
                ),
                3,
            ):
                choose(name, "file=" + name)
                wait(f"tabs={i}")
            wait("图片预览")
            shot("image")
            choose("counter.py", "file=counter.py")
            choose("关闭右侧", "关闭 6 项", True)
            choose("Main.gui", "file=Main.gui")
            v.click(27, 330)
            wait("design=1 ")
            shot("canvas")
            choose("counter.py", "file=counter.py")
            type_text("#")
            wait("dirty=1")
            page.write_bytes(initial + b"\n# external")
            v.command("save")
            wait("检测到外部修改")
            choose("从磁盘重载", "保留草稿", True)
            v.command("close")
            wait("放弃并关闭")
            v.command("discard")
            wait("tabs=1")
            choose("counter.py", "file=counter.py")
            choose("从磁盘重载", "已重载", True)
            choose("向右拆分", "文档已拆分", True)
            shot("split")
            choose("移回主文档组", "已移回主文档组", True)
            v.close()
            assert p.wait(6) == 0
        data = json.loads(workspace.read_bytes())
        assert data["recent"][0] == "counter.py" and len(data["documents"]) == 2
        with launch(out / f"{theme}-restore.log", args) as (p, wait):
            wait("file=counter.py")
            wait("tabs=2")
            v = View(p, "Simple Studio - Project")
            choose("关闭全部未修改", "关闭 2 项", True)
            v.close()
            assert p.wait(6) == 0
        page.write_bytes(initial)
print("Mixed document tabs, disk changes, batch closing, preview and restore passed")
