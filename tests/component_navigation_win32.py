"""Follow a tree instance, edit its definition and navigate to another call site."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(arg).resolve() for arg in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
source = b"""import "Action.gui";
component Main {
    Panel Root {
        Action First { }
        Action Second { }
    }
}
"""
child = b"""component Action {
    Panel Content {
        // Preserve the label
        Button Apply { Text: "Apply"; Height: 40; }
    }
}
"""


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        page = root / "Main.gui"
        part = root / "Action.gui"
        page.write_bytes(source)
        part.write_bytes(child)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.4)
                capture(v).save(out / f"{theme}-{name}.png")

            def menu(y, index, name):
                point = round(122 * v.scale) | (round(y * v.scale) << 16)
                for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
                    win32gui.PostMessage(
                        v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
                    )
                shot(name)
                v.click(180, y + 18 + index * 28)

            time.sleep(0.4)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.45)
            v.click(121, 178)
            wait("Action  First")
            time.sleep(0.45)
            menu(178, 9, "definition")
            wait("file=Action.gui")
            wait("Panel  Content")
            shot("inside")
            v.press(key.VK_DOWN)
            wait("Button  Apply")
            time.sleep(0.35)
            v.press(key.VK_F2)
            wait("重命名控件")
            time.sleep(0.35)
            type_text(v, "Confirm")
            v.press(key.VK_RETURN)
            wait("Button  Confirm")
            shot("edited")
            v.command("save")
            wait("已保存")
            assert part.read_bytes() == child.replace(
                b"Button Apply", b"Button Confirm"
            ), part.read_bytes()
            v.command("back")
            wait("file=Main.gui")
            wait("Action  First")
            shot("caller")
            menu(178, 9, "reenter")
            wait("file=Action.gui")
            wait("Panel  Content")
            time.sleep(0.45)
            menu(150, 11, "references")
            wait("组件实例    ·    Action")
            shot("list")
            type_text(v, "Second")
            wait("palette_bytes=6 selected=1")
            shot("match")
            v.press(key.VK_RETURN)
            wait("file=Main.gui")
            wait("Action  Second")
            shot("other")
            v.command("back")
            wait("file=Action.gui")
            wait("Panel  Content")
            shot("return")
            v.close()
            assert p.wait(6) == 0
        assert page.read_bytes() == source


for theme in ("dark", "light"):
    exercise(theme)
print("Both themes passed instance, definition edit, reverse navigation and history")
