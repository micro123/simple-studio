"""Build an application page through real Studio designer commands."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(a).resolve() for a in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)
source = b"""// This comment must survive editing.
component Main {
    Panel Root {
        // Add the workspace here.
    }
}
"""


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        page = root / "Main.gui"
        page.write_bytes(source)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")

        def shot(name):
            time.sleep(0.46)
            capture(v).save(out / f"{theme}-{name}.png")

        def choose(label):
            time.sleep(0.35)
            type_text(v, label)
            wait(f"palette_bytes={len(label.encode())} selected=1")
            time.sleep(0.25)
            v.press(key.VK_RETURN)

        def insert(label, count):
            time.sleep(0.4)
            v.click(26, 558)
            wait("控件库    ·")
            choose(label)
            wait(f"nodes={count} ")
            shot(str(count))

        def save():
            v.command("save")
            wait("已保存")
            return page.read_bytes()

        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.45)
            v.click(274, 72)
            wait("mode=canvas")
            shot("empty")
            insert("侧栏布局", 7)
            v.click(123, 311)
            wait("Panel  Panel2")
            insert("数据工具栏", 11)
            for label, count in (("数据表格", 15), ("双栏表单", 18), ("页尾状态", 19)):
                v.click(272, 652)
                wait("Panel  Panel2")
                insert(label, count)
            complete = save()
            assert complete.startswith(source.split(b"here.")[0] + b"here.")
            for text in ("GridColumn", "TextBox", "记录管理", "汇总", "就绪"):
                assert text.encode() in complete, complete
            v.command("undo")
            wait("nodes=18 ")
            time.sleep(0.45)
            v.command("redo")
            wait("nodes=19 ")
            time.sleep(0.5)
            v.click(394, 189)
            wait("TextBlock  TextBlock1")
            shot("heading")
            v.click(315, 72)
            wait("mode=split")
            shot("split")
            v.click(955, 458)
            type_text(v, "FontSize")
            v.press(key.VK_F6)
            shot("focused")
            ctrl(v, "A")
            type_text(v, "20")
            shot("typing")
            v.press(key.VK_RETURN)
            shot("after-submit")
            wait("dirty=1")
            shot("edited")
            expected = complete.replace(b"FontSize: 18;", b"FontSize: 20;", 1)
            assert save() == expected, page.read_bytes()
            v.close()
            assert p.wait(6) == 0
        with launch(out / f"{theme}-again.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.45)
            v.click(274, 72)
            wait("nodes=19 ")
            shot("reopened")
            assert page.read_bytes() == expected
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print(
    "Blank page, sidebar, toolbar, DataGrid, form, status, property edit and reopen passed"
)
