import ctypes
import shutil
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
    root = Path(tmp)
    page = root / "Main.gui"
    shutil.copy(
        Path(__file__).resolve().parents[1] / "examples/selection/Main.gui", page
    )
    original = page.read_bytes()
    with launch(
        exe.parent / "gesture.log",
        [exe, "--project", root, "--entry", page.name, "--verbose"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(274, 72)
        wait("mode=canvas")
        time.sleep(0.4)
        v.click(385, 168)
        wait("160 × 40 dp")
        time.sleep(0.25)
        v.press(ord("2"))
        wait("zoom=4.")
        time.sleep(0.55)
        capture(v).save(exe.parent / "zoom-selection.png")
        v.press(ord("0"))
        time.sleep(0.5)
        win32api.keybd_event(key.VK_CONTROL, 0, 0, 0)
        try:
            time.sleep(0.15)
            for msg, y in [
                (key.WM_LBUTTONDOWN, 168),
                (key.WM_MOUSEMOVE, 228),
                (key.WM_LBUTTONUP, 228),
            ]:
                win32gui.PostMessage(
                    v.window,
                    msg,
                    key.MK_CONTROL | int(msg != key.WM_LBUTTONUP),
                    round(385 * v.scale) | (round(y * v.scale) << 16),
                )
                time.sleep(0.22)
        finally:
            win32api.keybd_event(key.VK_CONTROL, 0, key.KEYEVENTF_KEYUP, 0)
        time.sleep(0.5)
        wait("nodes=4")
        capture(v).save(exe.parent / "copy-node.png")
        v.command("save")
        wait("已保存")
        assert page.read_bytes().count(b'Text: "Apply"') == 2
        v.command("undo")
        time.sleep(0.5)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == original
        v.close()
        assert p.wait(5) == 0
