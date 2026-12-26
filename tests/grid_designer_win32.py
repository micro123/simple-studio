"""Drag measured grid boundaries and exercise track and span edits in the workbench."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, ctrl, keyboard_modifier, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(arg).resolve() for arg in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
source = b"""component Main {
    Grid Matrix {
        Width: 360; Height: 180; Gap: 8; // unchanged
        ColumnSpec: "140,*"; RowSpec: "72,*";
        Panel First { Background: "#2874cc"; Grid.Column: 0; Grid.Row: 0; }
        Panel Last { Background: "#2aaa88"; Grid.Column: 1; Grid.Row: 1; }
    }
}"""


def exercise(root, theme):
    page = root / "Main.gui"
    page.write_bytes(source)
    args = [
        exe,
        "--verbose",
        "--project",
        root,
        "--entry",
        "Main.gui",
        "--workspace",
        root / theme,
    ]
    if theme == "light":
        args.append("--light")

    def shot(name):
        time.sleep(0.25)
        capture(v).save(out / f"{theme}-{name}.png")

    def saved():
        v.command("save")
        wait("已保存")
        time.sleep(0.24)
        return page.read_bytes()

    with launch(out / f"{theme}.log", args) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.35)
        v.click(27, 330)
        wait("360 × 180 dp")

        def drag(x, y, tx, ty, label):
            for kind, xp, yp in [
                (key.WM_MOUSEMOVE, x, y),
                (key.WM_LBUTTONDOWN, x, y),
                (key.WM_MOUSEMOVE, tx, ty),
                (key.WM_LBUTTONUP, tx, ty),
            ]:
                win32gui.PostMessage(
                    v.window,
                    kind,
                    0 if kind == key.WM_LBUTTONUP else 1,
                    round(xp * v.scale) | (round(yp * v.scale) << 16),
                )
                time.sleep(0.12)
                if xp == tx and yp == ty and kind == key.WM_MOUSEMOVE:
                    wait(label)
                    shot(label.split()[0])
            wait("360 × 180 dp")

        def choose(text):
            time.sleep(0.25)
            for c in text:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            wait(f"palette_bytes={len(text.encode())} selected=1")
            time.sleep(0.15)
            if text == "第 1 列 自动":
                shot("units")
            if text == "第 3 列 删除":
                shot("remove")
            v.press(key.VK_RETURN)

        def action(text):
            time.sleep(0.22)
            v.click(26, 429)
            wait("命令面板")
            choose("选区属性")
            wait("选区属性    ·")
            if text == "第 1 列 自动":
                shot("tracks")
            choose(text)
            time.sleep(0.38)

        v.click(958, 458)
        type_text(v, "ColumnSpec")
        v.press(key.VK_F6)
        wait("panel=ColumnSpec")
        time.sleep(0.35)
        ctrl(v, "A")
        type_text(v, "140[100:155],1*[180:]")
        shot("limits")
        v.press(key.VK_RETURN)
        time.sleep(0.45)
        limited = source.replace(b"140,*", b"140[100:155],1*[180:]")
        assert (actual := saved()) == limited, actual
        drag(470, 168, 500, 168, "155 / 197 dp")
        assert saved() == limited.replace(b"140[100:155],1*", b"155[100:155],197")
        action("第 1 列 自动")
        assert b"auto[100:155],197[180:]" in saved()
        for _ in range(3):
            v.command("undo")
            time.sleep(0.35)
        assert saved() == source
        v.click(958, 458)
        ctrl(v, "A")
        v.press(key.VK_BACK)
        time.sleep(0.35)
        drag(470, 168, 500, 168, "170 / 182 dp")
        drag(390, 210, 390, 230, "92 / 80 dp")
        resized = source.replace(b"140,*", b"170,182").replace(b"72,*", b"92,80")
        assert saved() == resized
        v.command("undo")
        wait("dirty=1")
        time.sleep(0.32)
        assert saved() == resized.replace(b"92,80", b"72,*")
        v.command("redo")
        wait("dirty=1")
        time.sleep(0.32)
        assert saved() == resized
        action("追加列")
        assert b"170,182,1*" in saved()
        action("第 3 列 删除")
        assert saved() == resized
        action("第 1 列 删除")
        wait("独占子项")
        action("第 1 列 自动")
        assert b"auto,182" in saved()
        action("第 1 列 比例")
        assert b"1*,182" in saved()
        action("第 1 列 固定")
        assert saved() == resized
        action("追加行")
        assert b"92,80,1*" in saved()
        action("第 3 行 删除")
        assert saved() == resized
        action("第 2 行 删除")
        wait("独占子项")
        action("第 1 行 自动")
        assert b"auto,80" in saved()
        action("第 1 行 比例")
        assert b"1*,80" in saved()
        action("第 1 行 固定")
        assert saved() == resized
        v.click(127, 176)
        wait("Panel  First")
        action("向右合并")
        assert b"Grid.ColumnSpan: 2;" in saved()
        shot("span")
        action("向下合并")
        merged = saved()
        assert b"Grid.RowSpan: 2;" in merged and b"Grid.ColumnSpan: 2;" in merged
        shot("both-spans")
        action("拆分单元格")
        split = saved()
        assert b"Grid.ColumnSpan: 1;" in split and b"Grid.RowSpan: 1;" in split
        shot("split")
        with keyboard_modifier(v, key.VK_SHIFT):
            v.click(122, 204)
            wait("multi=2 ")
        action("统一尺寸")
        sized = saved()
        assert sized.count(b"Width: 182;") == 2 and sized.count(b"Height: 80;") == 2
        shot("sized")
        v.command("undo")
        wait("dirty=1")
        time.sleep(0.3)
        assert b"Width: 182;" not in saved()
        v.close()
        assert proc.wait(6) == 0

    with launch(
        out / f"{theme}-limits.log", [exe, "--workspace", root / theme, "--verbose"]
    ) as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(27, 330)
        wait("design=")
        time.sleep(0.4)
        v.click(127, 176)
        wait("Panel  First")
        for name, value in (
            ("MinWidth", "90"),
            ("MaxWidth", "125"),
            ("MinHeight", "40"),
            ("MaxHeight", "66"),
        ):
            time.sleep(0.35)
            v.click(958, 458)
            time.sleep(0.2)
            if name != "MinWidth":
                ctrl(v, "A")
            type_text(v, name)
            wait(f"panel={name}   ·   布局")
            time.sleep(0.35)
            v.click(953, 516)
            time.sleep(0.2)
            v.press(key.VK_END)
            if name.startswith("Min"):
                v.press(key.VK_BACK)
            shot("edit-" + name)
            type_text(v, value)
            time.sleep(0.2)
            v.press(key.VK_RETURN)
            wait("dirty=1")
            if name == "MaxHeight":
                wait("125 × 66 dp    宽 90–125    高 40–66")
            time.sleep(0.4)
            actual = saved()
            assert f"{name}: {value};".encode() in actual, actual
            shot(name)
        assert b"// unchanged" in actual
        v.command("undo")
        wait("dirty=1")
        time.sleep(0.4)
        v.click(127, 176)
        wait("125 × 92 dp")
        time.sleep(0.35)
        assert b"MaxHeight:" not in saved()
        v.command("redo")
        wait("dirty=1")
        time.sleep(0.4)
        v.click(127, 176)
        wait("125 × 66 dp")
        time.sleep(0.35)
        assert saved() == actual
        v.close()
        assert proc.wait(5) == 0


with tempfile.TemporaryDirectory(dir=out) as tmp:
    for theme in ("dark", "light"):
        exercise(Path(tmp), theme)
print(
    "Both themes passed grid drag, history, add/delete, units, spans and child size constraints"
)
