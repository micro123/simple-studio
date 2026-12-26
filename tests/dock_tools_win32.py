"""Dock the live design controls and sample results without losing selection."""

import ctypes
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time

import win32con as k
import win32gui
from project_navigation_win32 import View, capture, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out, profile = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter", Path(tmp) / "counter"
    )
    os.environ["XDG_STATE_HOME"] = str(Path(tmp) / "state")
    for theme in ("dark", "light"):
        state = Path(tmp) / (theme + ".workspace")
        args = [exe, "--verbose", "--workspace", state]

        def shot(name):
            time.sleep(0.45)
            capture(v).save(out / f"{theme}-{name}.png")

        def choose(query, result):
            time.sleep(0.35)
            v.click(26, 429)
            wait("命令面板")
            time.sleep(0.25)
            type_text(v, query)
            wait(f"palette_bytes={len(query.encode())} selected=1")
            v.press(k.VK_RETURN)
            wait(result)

        with launch(
            out / f"{theme}.log",
            args
            + ["--project", root, "--entry", "Main.gui", "--candidate", profile]
            + (["--light"] if theme == "light" else []),
        ) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            shot("initial")
            v.click(27, 330)
            wait("design=1 ")
            shot("before")
            v.click(137, 230)
            wait("design=4 ")
            choose("归还工具箱", "工具箱与控件树已停靠")
            shot("docked")
            v.press(k.VK_DOWN)
            wait("design=5 ")
            shot("down")
            for msg, x, y in [
                (k.WM_LBUTTONDOWN, 315, 395),
                (k.WM_MOUSEMOVE, 330, 395),
                (k.WM_MOUSEMOVE, 689, 395),
                (k.WM_LBUTTONUP, 689, 395),
            ]:
                win32gui.PostMessage(
                    v.window,
                    msg,
                    0 if msg == k.WM_LBUTTONUP else 1,
                    round(x * v.scale) | (round(y * v.scale) << 16),
                )
                time.sleep(0.22)
                if msg == k.WM_MOUSEMOVE and x == 689:
                    shot("drop")
            shot("moved")
            v.close()
            assert p.wait(7) == 0
        saved = json.loads(state.read_bytes())
        assert saved["tools_open"]
        groups = saved["layout"]["hosts"][0]["root"]["children"]
        editors = next(g for g in groups if g["id"] == "editors")
        assert len(editors["panes"]) == 2 and editors["active"] == "design-tools"
        with launch(out / f"{theme}-restore.log", args) as (p, wait):
            wait("已恢复工作区")
            v = View(p, "Simple Studio - Project")
            shot("restore")
            choose("归还工具箱", "工具箱与控件树已归还画布")
            shot("returned")
            v.click(355, 72)
            time.sleep(0.35)
            choose("归还测试结果", "测试结果已停靠")
            shot("results")
            choose("归还测试结果", "测试结果已归还底栏")
            shot("bottom")
            choose("项目中心与发布", "项目中心")
            shot("home")
            choose("控件检查与追踪", "控件检查器")
            shot("inspector")
            v.close()
            assert p.wait(7) == 0
print("Design toolbox, tree input, workspace restore and test results passed")
