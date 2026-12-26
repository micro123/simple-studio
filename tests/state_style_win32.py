"""Check design-time state colors and reversible interaction-style references."""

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

source = b"""style Base { Background: "#254672"; Foreground: "#ffffff"; }
style Over { Background: "#236775"; }
style Down { Background: "#553376"; }
style Focus { Background: "#21588a"; }
style Off { Background: "#555960"; Foreground: "#ffffff"; }
style On { Background: "#196041"; }
style Invalid { Background: "#992a41"; }
component Main {
    Panel Options {
        Padding: 16; Gap: 10;
        ToggleButton Pin { Text: "Pin"; Width: 180; Height: 48; Style: "Base"; /* keep */
            Hover: "Over"; Pressed: "Down"; Disabled: "Off"; Selected: "On"; Error: "Invalid"; }
        Button Other { Text: "Other"; Width: 180; Height: 48; }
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

            def shot(name, color=None):
                time.sleep(0.4)
                image = capture(v)
                image.save(out / f"{theme}-{name}.png")
                if color:
                    target = tuple(bytes.fromhex(color))
                    pixels = image.crop(
                        tuple(round(x * v.scale) for x in (344, 152, 518, 194))
                    )
                    count = {
                        rgb: n
                        for n, rgb in pixels.getcolors(pixels.width * pixels.height)
                    }.get(target, 0)
                    assert count > 3000 * v.scale**2, (name, count, target)

            def action(*commands):
                time.sleep(0.35)
                v.click(26, 429)
                wait("命令面板")
                for query in ("选区属性", *commands):
                    time.sleep(0.35)
                    type_text(v, query)
                    wait(f"palette_bytes={len(query.encode())} selected=1")
                    time.sleep(0.2)
                    if query == "编辑焦点样式":
                        shot("edit")
                    v.press(key.VK_RETURN)

            def save():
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
            shot("initial")
            action("编辑焦点样式", "Focus")
            wait("dirty=1")
            changed = save()
            assert changed == source.replace(
                b"ToggleButton Pin {", b'ToggleButton Pin { Focused: "Focus";'
            ), changed
            for state, name, color in (
                ("悬停", "hover", "236775"),
                ("按下", "pressed", "553376"),
                ("焦点", "focused", "21588a"),
                ("禁用", "disabled", "555960"),
                ("错误", "error", "992a41"),
                ("选中", "selected", "196041"),
                ("普通", "normal", "254672"),
            ):
                action("预演" + state)
                wait("预演" + state + "    仅显示样式")
                shot(name, color)
            action("结束预演")
            wait("已结束预演")
            shot("end")
            v.command("undo")
            wait("dirty=1")
            assert save() == source
            v.command("redo")
            wait("dirty=1")
            assert save() == changed
            v.close()
            assert p.wait(6) == 0
        with launch(out / f"{theme}-reopen.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.35)
            v.click(120, 177)
            wait("design=2 ")
            action("预演焦点")
            wait("预演焦点    仅显示样式")
            shot("reopened", "21588a")
            v.click(120, 204)
            wait("design=3 ")
            shot("other", "254672")
            v.click(120, 177)
            wait("design=2 ")
            action("编辑焦点样式", "解除交互样式")
            wait("dirty=1")
            assert b"Focused:" not in save()
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Design state styles passed in both themes")
