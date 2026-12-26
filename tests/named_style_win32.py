"""Exercise named style extraction, overrides and references without foreground input."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, capture, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(exist_ok=True, parents=True)
source = b"""component Main {
    Panel Settings {
        Padding: 16; Gap: 10;
        Button Apply { Text: "Apply"; Width: 160; Height: 40; FontSize: 18; /* keep */ Background: "#1454bb"; Foreground: "#ffffff"; }
        Button Revert { Text: "Revert"; Width: 160; Height: 40; FontSize: 24; }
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
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.35)
                capture(v).save(out / f"{theme}-{name}.png")

            def action(command):
                time.sleep(0.35)
                v.click(26, 429)
                wait("命令面板")
                for query in ("选区属性", command):
                    time.sleep(0.3)
                    type_text(v, query)
                    wait(f"palette_bytes={len(query.encode())} selected=1")
                    time.sleep(0.18)
                    if query.startswith("样式引用"):
                        shot("references")
                    v.press(key.VK_RETURN)

            def saved():
                time.sleep(0.5)
                v.command("save")
                wait("已保存")
                return page.read_bytes()

            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.35)
            v.click(120, 177)
            wait("design=2 ")
            action("提取共享样式")
            wait("提取共享样式")
            shot("name")
            type_text(v, "Card")
            v.press(key.VK_RETURN)
            wait("dirty=1")
            extracted = saved()
            assert (
                b"style Card {" in extracted
                and b'Style: "Card"; /* keep */' in extracted
            ), extracted
            shot("extracted")
            v.command("undo")
            wait("dirty=1")
            assert saved() == source
            v.command("redo")
            wait("dirty=1")
            assert saved() == extracted
            time.sleep(0.4)
            v.click(110, 204)
            wait("design=3 ")
            action("应用样式")
            wait("dirty=1")
            applied = saved()
            assert applied.count(b'Style: "Card";') == 2 and b"FontSize: 24;" in applied
            shot("override")
            action("更新共享样式")
            wait("dirty=1")
            changed = saved()
            assert (
                changed.count(b"FontSize: 24;") == 1 and b"FontSize: 18;" not in changed
            )
            shot("shared")
            action("解除样式关联")
            wait("dirty=1")
            assert saved().count(b'Style: "Card";') == 1
            shot("detached")
            v.command("undo")
            wait("dirty=1")
            assert saved() == changed
            time.sleep(0.4)
            v.click(110, 204)
            time.sleep(0.4)
            action("样式引用")
            offset = changed.index(b"Button Apply")
            wait(f"range={offset}-{offset + 6}")
            shot("source")
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Named styles passed in both themes")
