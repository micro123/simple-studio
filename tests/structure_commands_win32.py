"""Run on an isolated desktop. Verify actual workbench tree edits and saved GUI source."""

import ctypes
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, keyboard_modifier, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(value).resolve() for value in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)
example = Path(__file__).resolve().parents[1] / "examples/counter"


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as temp:
        root = Path(temp)
        shutil.copytree(example, root, dirs_exist_ok=True)
        page = root / "Main.gui"
        original = page.read_bytes().replace(
            b"Panel Root {", b"Panel Root { // Count stays here"
        )
        page.write_bytes(original)
        args = [
            exe,
            "--project",
            root,
            "--entry",
            "Main.gui",
            "--workspace",
            root / "session",
            "--verbose",
        ]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (proc, wait):
            wait("file=Main.gui")
            v = View(proc, "Simple Studio - Project")
            time.sleep(0.3)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.4)

            def pointer(kind, y, button=0):
                win32gui.PostMessage(
                    v.window,
                    kind,
                    button,
                    round(122 * v.scale) | (round(y * v.scale) << 16),
                )

            def shot(name):
                time.sleep(0.28)
                capture(v).save(out / f"{theme}-{name}.png")

            def menu(y, item):
                pointer(key.WM_MOUSEMOVE, y)
                pointer(key.WM_RBUTTONDOWN, y, 2)
                pointer(key.WM_RBUTTONUP, y)
                time.sleep(0.25)
                if item == 5:
                    shot("menu")
                v.click(180, y + 18 + item * 28)
                time.sleep(0.34)

            def drag(start, end):
                pointer(key.WM_MOUSEMOVE, start)
                pointer(key.WM_LBUTTONDOWN, start, 1)
                time.sleep(0.1)
                pointer(key.WM_MOUSEMOVE, end, 1)
                time.sleep(0.15)
                pointer(key.WM_LBUTTONUP, end)
                time.sleep(0.36)

            def rename(name):
                v.press(key.VK_F2)
                wait("重命名控件")
                time.sleep(0.2)
                for c in name:
                    win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
                v.press(key.VK_RETURN)

            v.click(122, 204)
            wait("design=3 ")
            rename("Root")
            wait("already used")
            shot("conflict")
            v.press(key.VK_ESCAPE)
            time.sleep(0.2)
            rename("Total")
            wait("TextBlock  Total")
            time.sleep(0.3)
            v.command("undo")
            wait("dirty=0")
            time.sleep(0.25)
            v.command("redo")
            wait("dirty=1")
            time.sleep(0.25)
            v.command("save")
            wait("已保存")
            named = original.replace(b"TextBlock Count", b"TextBlock Total")
            assert page.read_bytes() == named
            menu(204, 5)
            wait("Panel  Panel1")
            shot("wrap")
            drag(204, 231)
            wait("不能放到自身")
            time.sleep(0.35)
            drag(177, 204)
            wait("已移动控件")
            shot("reparented")
            v.command("save")
            wait("已保存")
            parented = page.read_bytes()
            assert (
                parented.index(b"Panel Panel1")
                < parented.index(b"TextBlock Total")
                < parented.index(b'Text: "Counter"')
                < parented.index(b"Button Increment")
            )
            v.command("undo")
            wait("dirty=1")
            time.sleep(0.45)
            v.click(122, 204)
            time.sleep(0.3)
            menu(204, 6)
            wait("nodes=7 ")
            time.sleep(0.4)
            v.click(122, 150)
            time.sleep(0.3)
            menu(150, 4)
            wait("nodes=8 ")
            shot("inserted")
            v.press(key.VK_DELETE)
            wait("nodes=7 ")
            time.sleep(0.35)
            v.click(122, 204)
            time.sleep(0.3)
            menu(204, 2)
            wait("已复制 1 个控件")
            v.click(122, 150)
            time.sleep(0.35)
            menu(150, 3)
            wait("nodes=8 ")
            shot("pasted")
            v.command("undo")
            wait("nodes=7 ")
            time.sleep(0.4)
            v.click(122, 204)
            time.sleep(0.35)
            menu(204, 1)
            wait("nodes=6 ")
            menu(150, 3)
            wait("nodes=7 ")
            v.command("undo")
            wait("nodes=6 ")
            time.sleep(0.3)
            v.command("undo")
            wait("nodes=7 ")
            time.sleep(0.3)
            v.click(122, 177)
            wait("design=2 ")
            with keyboard_modifier(v, key.VK_SHIFT):
                v.click(122, 204)
                wait("multi=2 ")
            shot("selected")
            drag(204, 242)
            wait("已移动控件")
            wait("已选 2 项")
            shot("moved")
            v.command("save")
            wait("已保存")
            moved = page.read_bytes()
            assert (
                moved.index(b"Button Increment")
                < moved.index(b'Text: "Counter"')
                < moved.index(b"TextBlock Total")
                < moved.index(b"TextBlock Phase")
            )
            assert b"// Count stays here" in moved
            v.command("undo")
            wait("dirty=1")
            time.sleep(0.3)
            v.command("redo")
            wait("dirty=0")
            time.sleep(0.3)
            v.close()
            assert proc.wait(6) == 0
        with launch(
            out / f"{theme}-reopen.log",
            [exe, "--workspace", root / "session", "--verbose"],
        ) as (proc, wait):
            wait("file=Main.gui")
            v = View(proc, "Simple Studio - Project")
            time.sleep(0.3)
            v.click(27, 330)
            wait("nodes=7 ")
            shot("reopened")
            assert page.read_bytes() == moved
            v.close()
            assert proc.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Both themes passed tree edits, history, persistence and selection")
