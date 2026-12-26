"""Recover a two-file extraction after an interrupted Studio session."""

import ctypes
import json
import shutil
import sys
import tempfile
import time
from pathlib import Path
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="恢复 测试 ") as tmp:
    work = Path(tmp)
    root = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/editing", work / "editing"
    )
    page = root / "Main.gui"
    target = root / "NewPart.gui"
    original = page.read_bytes()
    state = work / "draft.workspace"
    backup = work / "draft.workspace.recovery"
    args = [
        studio,
        "--project",
        root,
        "--entry",
        "Main.gui",
        "--workspace",
        state,
        "--verbose",
    ]
    with launch(work / "extract.log", args) as (p, wait):
        wait("file=Main.gui")
        view = View(p, "Simple Studio - Project")
        time.sleep(0.3)
        view.click(27, 330)
        wait("design=1")
        time.sleep(0.2)
        view.click(109, 178)
        wait("TextBlock  Heading")
        view.click(1040, 112)
        wait("预览变更")
        view.click(1040, 112)
        wait("2 个文件")
        view.command("undo")
        wait("1 个文件")
        wait("Panel  Dashboard    ·")
        view.command("redo")
        wait("2 个文件")
        for _ in range(80):
            if backup.exists() and "extraction" in json.loads(backup.read_bytes()):
                break
            time.sleep(0.1)
        else:
            raise AssertionError("missing recovery record")
        assert not target.exists() and page.read_bytes() == original
        p.kill()
        p.wait(5)
    with launch(work / "recover.log", [studio, "--workspace", state, "--verbose"]) as (
        p,
        wait,
    ):
        wait("2 个文件")
        assert "已恢复未保存草稿" in (work / "recover.log").read_text(encoding="utf8")
        view = View(p, "Simple Studio - Project")
        page.write_bytes(original + b"// changed\n")
        time.sleep(0.3)
        view.command("save")
        wait("检测到外部修改")
        assert (
            not target.exists()
            and page.read_bytes().endswith(b"// changed\n")
            and backup.exists()
        )
print("Cross-file extract, undo, redo, recovery and external conflict passed")
