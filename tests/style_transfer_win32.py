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
        exe.parent / "style.log",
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
            capture(v).save(exe.parent / "style-options.png")
            choose(text)

        time.sleep(0.35)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.45)
        v.click(383, 168)
        wait("160 × 40 dp")
        action("复制本地样式")
        wait("已复制")
        v.click(383, 218)
        wait("120 × 40 dp")
        action("粘贴属性")
        wait("dirty=1")
        time.sleep(0.55)
        v.command("save")
        wait("已保存")
        assert page.read_bytes().count(b"FontSize: 20") == 2
        v.command("undo")
        time.sleep(0.45)
        v.click(383, 218)
        time.sleep(0.4)
        action("对齐  下右")
        wait("dirty=1")
        time.sleep(0.5)
        v.command("save")
        wait("已保存")
        assert b'HorizontalAlignment: "End"' in page.read_bytes()
        v.command("undo")
        time.sleep(0.5)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == original
        v.close()
        assert p.wait(6) == 0
