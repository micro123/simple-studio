"""Quick commands, project files and workbench presets on a real desktop."""

import ctypes
import sys
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[1] / "examples/project"
for theme in ("dark", "light"):
    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
    if theme == "light":
        args.append("--light")
    with launch(exe.parent / "commands.log", args) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def choose(y, title, query, result):
            time.sleep(0.35)
            v.click(26, y)
            wait(title)
            # The native input session starts after the popup frame is presented.
            time.sleep(0.15)
            for c in query:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            wait(f"palette_bytes={len(query.encode())} selected=1")
            time.sleep(0.15)
            capture(v).save(exe.parent / f"{theme}-{y}.png")
            v.press(key.VK_RETURN)
            wait(result)

        choose(386, "快速打开", "Parts", "file=Parts.gui")
        choose(429, "命令面板", "固定或", "文档已固定")
        choose(386, "快速打开", "Main", "file=Main.gui")
        choose(429, "命令面板", "关闭其他", "已保留当前")
        choose(472, "工作台布局", "代码", "代码布局")
        choose(472, "工作台布局", "设计", "设计布局")
        choose(472, "工作台布局", "调试", "panels=P-I")
        assert (
            "tabs=2"
            in (exe.parent / "commands.log").read_text(encoding="utf8").splitlines()[-1]
        )
        v.close()
        assert p.wait(6) == 0
print("Both themes passed")
