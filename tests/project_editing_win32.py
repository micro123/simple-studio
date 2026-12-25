"""Exercise typed corrections, completion, exact undo and saved source."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio = Path(sys.argv[1]).resolve()
example = (
    Path(__file__).resolve().parents[1] / "examples/editing/Main.gui"
).read_bytes()
with tempfile.TemporaryDirectory(dir=studio.parent) as temp:
    root = Path(temp)
    page = root / "Main.gui"
    for light in (False, True):
        source = example.replace(b"FontSize: 20", b'FontSize: "large"').replace(
            b"Wrap: true;", b"Wrap: true; // keep this"
        )
        page.write_bytes(source)
        args = [studio, "--project", root, "--entry", "Main.gui", "--verbose"]
        if light:
            args.append("--light")
        with launch(root / "editing.log", args) as (p, wait):
            wait("1 处待核对")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.25)
            v.press(key.VK_F8)
            offset = source.index(b'"large"')
            wait(f"range={offset}-{offset + 7}")
            wait("属性值无效")
            v.press(key.VK_F9)
            wait("panel=TextBlock.FontSize")
            time.sleep(0.25)
            v.click(891, 654)
            v.press(key.VK_END)
            for _ in range(7):
                v.press(key.VK_BACK)
            for ch in "24":
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)
            time.sleep(0.12)
            v.click(1043, 654)
            wait("dirty=1")
            wait("0 处待核对")
            v.press(key.VK_F9)
            wait("panels=PO-")
            v.click(523, 282)
            v.press(key.VK_F9)
            wait("panel=TextBlock.Wrap")
            time.sleep(0.3)
            v.click(1052, 340)
            time.sleep(0.25)
            v.click(955, 380)
            time.sleep(0.25)
            v.click(785, 373)
            time.sleep(0.3)
            wait("dirty=1")
            v.command("save")
            wait("已保存")
            fixed = source.replace(b'"large"', b"24").replace(
                b"Wrap: true", b"Wrap: false"
            )
            assert page.read_bytes() == fixed
            v.command("undo")
            wait("dirty=1")
            v.command("undo")
            wait("1 处待核对")
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == source
            v.close()
            assert p.wait(6) == 0

        page.write_bytes(example.replace(b"FontSize:", b"FontS:"))
        with launch(root / "complete.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.25)
            v.click(565, 262)
            v.click(90, 72)
            time.sleep(0.15)
            v.press(key.VK_RETURN)
            wait("源码补全    FontSize")
            v.press(key.VK_RETURN)
            wait("dirty=1")
            v.command("save")
            wait("已保存")
            assert page.read_bytes() == example
            v.close()
            assert p.wait(6) == 0
print(
    "Both themes passed typed correction, boolean choice, byte-exact undo and completion"
)
