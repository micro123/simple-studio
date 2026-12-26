"""Edit static collection entries in the shared property grid."""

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

        def action(query):
            time.sleep(0.35)
            v.click(26, 429)
            wait("命令面板")
            choose("选区属性")
            wait("选区属性    ·")
            shot(query + "-list")
            choose(query)

        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.45)
            v.click(315, 72)
            wait("mode=split")
            for name, kind, field, size, expected in [
                ("数据表格", "GridColumn", "Title", 5, 'Title: "数量";'),
                ("分页视图", "TabItem", "Header", 6, 'Header: "数量";'),
                ("文件菜单", "MenuItem", "Text", 4, 'Text: "数量";'),
            ]:
                insert(name, size)
                action("追加集合项")
                wait(f"nodes={size + 1} ")
                shot(kind + "-added")
                added = save()
                if kind == "GridColumn":
                    assert b"Id: 4;" in added and b"Field: 4;" in added, added
                if kind == "TabItem":
                    assert b'Key: "page1";' in added, added
                time.sleep(0.3)
                v.press(key.VK_LEFT)
                wait("design=2 ")
                action("编辑第 1 项")
                wait("在属性表编辑")
                shot(kind + "-selected")
                v.click(954, 458)
                time.sleep(0.25)
                if kind != "GridColumn":
                    ctrl(v, "A")
                type_text(v, field)
                time.sleep(0.35)
                v.press(key.VK_F6)
                shot(kind + "-focus")
                ctrl(v, "A")
                type_text(v, "数量")
                time.sleep(0.25)
                v.press(key.VK_RETURN)
                shot("after-submit")
                wait("dirty=1")
                shot(kind + "-edited")
                changed = save()
                assert expected.encode() in changed, changed
                for i in range(3):
                    time.sleep(0.4)
                    v.command("undo")
                    time.sleep(0.5)
                    if i == 0:
                        assert save() == added
                wait("nodes=1 ")
                time.sleep(0.4)
                assert save() == source
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Static grid, tab and menu collection insert, edit, save and undo passed")
