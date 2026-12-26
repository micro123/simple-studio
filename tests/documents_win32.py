"""Use one workbench for a mixed project, disk conflicts and workspace restore."""

import ctypes
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from PIL import Image
from project_navigation_win32 import View, capture, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(p).resolve() for p in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)


def choose(v, wait, text, result, command=False):
    time.sleep(0.25)
    v.click(26, 429 if command else 386)
    wait("命令面板" if command else "快速打开")
    time.sleep(0.2)
    type_text(v, text)
    wait(f"palette_bytes={len(text.encode())} selected=1")
    v.press(key.VK_RETURN)
    wait(result)
    time.sleep(0.25)


def shot(v, theme, name):
    time.sleep(0.3)
    image = capture(v)
    image.save(out / f"{theme}-{name}.png")
    return image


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
    Image.new("RGB", (64, 64), "#da5645").save(
        root / "badge.ico", sizes=[(32, 32), (64, 64)]
    )
    (root / "badge.svg").write_bytes(
        b'<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32"/>'
    )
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

            choose(v, wait, "counter.py", "file=counter.py")
            wait("tabs=2")
            wait("type=PY mode=UTF-8 caret_visible=1")
            shot(v, theme, "python")
            type_text(v, "#")
            wait("dirty=1")
            v.command("undo")
            wait("dirty=0")
            v.command("redo")
            wait("dirty=1")
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == b"#" + initial
            page.write_bytes(initial)
            choose(v, wait, "磁盘差异", "磁盘差异    保留编辑器内容", True)
            shot(v, theme, "diff")
            v.press(key.VK_RETURN)
            wait("range=0-")
            choose(v, wait, "从磁盘重载", "已重载    counter.py", True)
            choose(v, wait, "counter.py", "file=counter.py")
            wait("tabs=2")
            for i, name in enumerate(
                (
                    "counter.lua",
                    "increment.cpp",
                    "app.json",
                    "startup.xml",
                    "labels.po",
                    "badge.svg",
                    "badge.ico",
                    "sample.png",
                ),
                3,
            ):
                choose(v, wait, name, "file=" + name)
                wait(f"tabs={i}")
                ext = Path(name).suffix[1:].upper()
                if ext in ("ICO", "PNG"):
                    wait(f"type={ext} mode=只读 caret_visible=0")
                    wait("图片预览    " + name)
                    rgb = shot(v, theme, name)
                    color = (218, 86, 69) if name.endswith(".ico") else (42, 168, 144)
                    assert (
                        rgb.getpixel((round(490 * v.scale), round(344 * v.scale)))
                        == color
                    )
                    continue
                wait(f"type={ext} mode=UTF-8 caret_visible=1")
                textfile = root / name
                before = textfile.read_bytes()
                type_text(v, " ")
                wait("dirty=1")
                v.command("undo")
                wait("dirty=0")
                v.command("redo")
                wait("dirty=1")
                v.command("save")
                wait("已保存")
                assert textfile.read_bytes() == b" " + before, (
                    name,
                    textfile.read_bytes()[:24],
                )
                shot(v, theme, name)
                v.command("undo")
                wait("dirty=1")
                v.command("save")
                wait("已保存")
                assert textfile.read_bytes() == before
            choose(v, wait, "counter.py", "file=counter.py")
            wait("type=PY mode=UTF-8 caret_visible=1")
            choose(v, wait, "关闭右侧", "关闭 8 项", True)
            choose(v, wait, "Main.gui", "file=Main.gui")
            wait("type=GUI mode=UTF-8 caret_visible=1")
            v.click(27, 330)
            wait("design=1 ")
            shot(v, theme, "canvas")
            choose(v, wait, "counter.py", "file=counter.py")
            type_text(v, "#")
            wait("dirty=1")
            page.write_bytes(initial + b"\n# external")
            v.command("save")
            wait("检测到外部修改")
            choose(v, wait, "从磁盘重载", "保留草稿", True)
            v.command("close")
            wait("放弃并关闭")
            v.command("discard")
            wait("tabs=1")
            choose(v, wait, "counter.py", "file=counter.py")
            choose(v, wait, "从磁盘重载", "已重载", True)
            choose(v, wait, "向右拆分", "文档已拆分", True)
            shot(v, theme, "split")
            choose(v, wait, "移回主文档组", "已移回主文档组", True)
            v.close()
            assert p.wait(6) == 0
        data = json.loads(workspace.read_bytes())
        assert data["recent"][0] == "counter.py" and len(data["documents"]) == 2
        with launch(out / f"{theme}-restore.log", args) as (p, wait):
            wait("file=counter.py")
            wait("tabs=2")
            v = View(p, "Simple Studio - Project")
            choose(v, wait, "关闭全部未修改", "关闭 2 项", True)
            v.close()
            assert p.wait(6) == 0
        page.write_bytes(initial)
print("Mixed document tabs, disk changes, batch closing, preview and restore passed")
