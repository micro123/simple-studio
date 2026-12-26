import ctypes
import json
import os
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    os.environ["XDG_STATE_HOME"] = tmp
    state = Path(tmp) / "test.workspace"
    for run in range(2):
        args = [exe, "--workspace", state, "--verbose"]
        if not run:
            args.extend(
                [
                    "--project",
                    Path(__file__).resolve().parents[1] / "examples/project",
                    "--entry",
                    "Main.gui",
                ]
            )
        with launch(exe.parent / "layouts.log", args) as (p, wait):
            wait("file=")
            v = View(p, "Simple Studio - Project")

            def choose(y, title, q, result):
                time.sleep(0.35)
                v.click(26, y)
                wait(title)
                for c in q:
                    win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
                time.sleep(0.3)
                v.press(key.VK_RETURN)
                wait(result)

            if not run:
                choose(386, "快速打开", "Parts", "file=Parts.gui")
                choose(429, "命令面板", "固定或", "文档已固定")
                choose(429, "命令面板", "向右拆分", "文档已拆分")
                choose(472, "工作台布局", "保存自定义一", "自定义一已保存")
                choose(429, "命令面板", "移回主", "已移回主")
            else:
                choose(472, "工作台布局", "应用自定义一", "自定义一已应用")
                time.sleep(0.5)
                capture(v).save(exe.parent / "split.png")
                win32gui.SetForegroundWindow(v.window)
                for msg, x, y in [
                    (key.WM_LBUTTONDOWN, 800, 106),
                    (key.WM_MOUSEMOVE, 760, 112),
                    (key.WM_MOUSEMOVE, 555, 415),
                    (key.WM_LBUTTONUP, 555, 415),
                ]:
                    win32api.SetCursorPos(
                        win32gui.ClientToScreen(
                            v.window, (round(x * v.scale), round(y * v.scale))
                        )
                    )
                    if msg != key.WM_MOUSEMOVE:
                        win32api.mouse_event(
                            key.MOUSEEVENTF_LEFTDOWN
                            if msg == key.WM_LBUTTONDOWN
                            else key.MOUSEEVENTF_LEFTUP,
                            0,
                            0,
                        )
                    time.sleep(0.3)
                capture(v).save(exe.parent / "joined.png")
            v.close()
            assert p.wait(5) == 0
            data = json.loads(state.read_text(encoding="utf8"))
            if run:
                assert (
                    len(data["layout"]["hosts"][0]["root"]["children"][-1]["panes"])
                    == 2
                )
            assert data["pinned"] == ["Parts.gui"] and "自定义一" in data["presets"]
