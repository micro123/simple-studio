"""Edit options, chart series, a gradient and templates using the design palette."""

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
source = (
    Path(__file__).resolve().parents[1] / "examples/collections/Main.gui"
).read_bytes()


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        page = root / "Main.gui"
        page.write_bytes(source)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.36)
                capture(v).save(out / f"{theme}-{name}.png")

            def saved():
                time.sleep(0.45)
                v.command("save")
                wait("已保存")
                return page.read_text(encoding="utf-8")

            def action(label):
                time.sleep(0.32)
                v.click(26, 429)
                wait("命令面板")
                for query in ("选区属性", label):
                    time.sleep(0.27)
                    type_text(v, query)
                    time.sleep(0.22)
                    if query == label:
                        shot(query)
                    wait(f"palette_bytes={len(query.encode())} selected=1")
                    v.press(key.VK_RETURN)
                time.sleep(0.4)

            def edit(label, text):
                action(label)
                shot("edit-" + label)
                type_text(v, text)
                time.sleep(0.2)
                v.press(key.VK_RETURN)

            def select(y, name):
                time.sleep(0.4)
                v.click(120, y)
                wait(name)

            time.sleep(0.4)
            v.click(27, 330)
            wait("design=1 ")
            shot("start")
            select(177, "ComboBox  Period")
            action("追加选项")
            assert "item1" in saved()
            edit("第 2 选项 名称", "上周")
            assert "上周" in saved()
            edit("第 2 选项 稳定键", "week")
            wait("请使用不重复的有效键")
            shot("conflict")
            ctrl(v, "A")
            type_text(v, "previous")
            v.press(key.VK_RETURN)
            assert "previous" in saved()
            action("第 2 选项 上移")
            moved = saved()
            assert moved.index("previous") < moved.index("week")
            action("第 1 选项 删除")
            assert "previous" not in saved()
            v.command("undo")
            assert saved() == moved
            select(204, "CartesianChart  Trend")
            action("追加系列")
            assert "系列 2" in saved()
            edit("第 2 系列 名称", "收入")
            assert "收入" in saved()
            edit("第 2 系列 数值", "4,5,3")
            assert "[4,5,3]" in saved()
            action("第 2 系列 类型 Bar")
            assert "Bar" in saved()
            shot("chart")
            select(231, "Border  Banner")
            action("横向渐变画刷")
            assert "Horizontal,#2454a8,#008477" in saved()
            v.click(275, 72)
            wait("mode=canvas")
            shot("gradient")
            v.click(315, 72)
            wait("mode=split")
            shot("split")
            select(286, "TreeView  Groups")
            action("追加行模板 RecordRow")
            assert 'Component: "RecordRow"' in saved()
            shot("tree")
            v.click(124, 288)
            time.sleep(0.3)
            v.press(key.VK_DOWN)
            wait("ListView  Transactions")
            action("追加空态模板 NoRecords")
            final = saved()
            assert 'Component: "NoRecords"' in final and "Empty: true" in final
            shot("list")
            v.command("undo")
            assert 'Component: "NoRecords"' not in saved()
            v.command("redo")
            assert saved() == final
            v.close()
            assert p.wait(5) == 0
        with launch(out / f"{theme}-reopen.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.45)
            v.click(27, 330)
            wait("design=1 ")
            shot("reopen")
            assert page.read_text(encoding="utf-8") == final
            v.close()
            assert p.wait(5) == 0


for theme in ["dark", "light"]:
    exercise(theme)
print("Both themes passed options, series, gradient, templates and reopen")
