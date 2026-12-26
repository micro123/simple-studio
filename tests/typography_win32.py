import ctypes
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    page = Path(tmp) / "Main.gui"
    shutil.copy(
        Path(__file__).resolve().parents[1] / "examples/selection/Main.gui", page
    )
    original = page.read_bytes()
    with launch(
        exe.parent / "typography.log",
        [exe, "--project", tmp, "--entry", "Main.gui", "--verbose"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def choose(text):
            time.sleep(0.32)
            for c in text:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            time.sleep(0.32)
            v.press(key.VK_RETURN)

        def action(text):
            time.sleep(0.42)
            v.click(26, 429)
            wait("命令面板")
            choose("选区属性")
            time.sleep(0.55)
            capture(v).save(exe.parent / "recent-options.png")
            choose(text)

        time.sleep(0.35)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.45)
        v.click(383, 168)
        wait("160 × 40 dp")
        action("字体 标题")
        wait("dirty=1")
        time.sleep(0.6)
        v.command("save")
        wait("已保存")
        assert (
            b"FontSize: 24" in page.read_bytes()
            and b"FontWeight: 600" in page.read_bytes()
        )
        action("历史 FontSize 20")
        wait("dirty=1")
        time.sleep(0.55)
        v.command("save")
        wait("已保存")
        assert b"FontSize: 20" in page.read_bytes()
        capture(v).save(exe.parent / "font-result.png")
        for _ in range(2):
            v.command("undo")
            time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == original
        v.close()
        assert p.wait(6) == 0
