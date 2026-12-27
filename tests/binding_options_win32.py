"""Drive expression and command edits against the ledger binding schema."""

import ctypes
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(x).resolve() for x in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/ledger",
            Path(tmp) / "ledger",
        )
        page = root / "Main.gui"
        original = """component Main {
    Panel Root { Height: 240; Padding: 12; Gap: 6;
        TextBlock Label { Text: "Label"; Height: 32; }
        Button Choose { Text: "Select"; Height: 36; }
    }
}
"""
        page.write_text(original)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.4)
                capture(v).save(out / f"{theme}-{name}.png")

            def choose(label, event=False):
                time.sleep(0.35)
                v.click(1001 if event else 951, 427)
                wait("事件    ·" if event else "数据绑定    ·    Label.Text")
                time.sleep(0.35)
                type_text(v, label)
                wait(f"palette_bytes={len(label.encode())} selected=1")
                shot(label)
                v.press(key.VK_RETURN)
                time.sleep(0.43)

            def submit(value):
                ctrl(v, "A")
                type_text(v, value)
                time.sleep(0.22)
                v.press(key.VK_RETURN)
                time.sleep(0.42)

            def save():
                v.command("save")
                wait("已保存")
                time.sleep(0.42)
                return page.read_text()

            time.sleep(0.5)
            v.click(315, 72)
            wait("mode=split")
            time.sleep(0.4)
            v.click(106, 177)
            wait("TextBlock  Label")
            time.sleep(0.3)
            v.click(943, 456)
            type_text(v, "Text")
            time.sleep(0.42)
            choose("条件文本 script.loading")
            submit("加载中|就绪")
            assert 'script.loading ? "加载中" : "就绪"' in save()
            shot("condition")
            choose("格式文本 script.amount")
            submit("金额")
            wait("请保留 {0}")
            shot("invalid")
            submit("金额 {0}")
            assert 'tr("金额 {0}", script.amount)' in save()
            shot("format")
            choose("空值替代 script.selected")
            submit("无选择")
            assert 'script.selected == "" ? "无选择" : script.selected' in save()
            shot("fallback")
            v.click(110, 204)
            wait("Button  Choose")
            choose("固定参数 edit", True)
            submit("2")
            assert 'script.edit("2")' in save()
            choose("字段参数 edit script.selected", True)
            assert "script.edit(script.selected)" in save()
            shot("argument")
            assert "挂载失败" not in (out / f"{theme}.log").read_text(encoding="utf8")
            for _ in range(5):
                v.command("undo")
                time.sleep(0.42)
            assert save() == original
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Condition, format, empty text, command arguments and history passed")
