"""Edit options, chart series, a gradient and templates using the design palette."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(a).resolve() for a in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)
source = b"""component Main {
    Border Box {
        Width: 240; Height: 96; Padding: "1,2,3,4";
        IsEnabled: true; BackgroundGradient: "Horizontal,#2454a8,#008477";
        TextBlock { Text: "Demo"; Foreground: "#ffffff"; }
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
                time.sleep(0.36)
                capture(v).save(out / f"{theme}-{name}.png")

            def saved():
                time.sleep(0.45)
                v.command("save")
                wait("已保存")
                time.sleep(0.38)
                return page.read_text(encoding="utf-8")

            time.sleep(0.4)
            v.click(27, 330)
            wait("design=1 ")
            for field, value in [
                ("Padding", "6,8,10,12"),
                ("BackgroundGradient", "Vertical,#112288,#118877"),
                ("IsEnabled", "false"),
            ]:
                time.sleep(0.36)
                v.click(958, 458)
                ctrl(v, "A")
                type_text(v, field)
                time.sleep(0.3)
                v.press(key.VK_F6)
                time.sleep(0.3)
                shot(field)
                if field == "Padding":
                    for i, part in enumerate(value.split(",")):
                        if i:
                            v.press(key.VK_TAB)
                        time.sleep(0.12)
                        ctrl(v, "A")
                        type_text(v, part)
                    shot("sides")
                    x, y = win32gui.ClientToScreen(
                        v.window, (round(940 * v.scale), round(540 * v.scale))
                    )
                    win32gui.PostMessage(
                        v.window,
                        key.WM_MOUSEWHEEL,
                        (-120 & 65535) << 16,
                        (x & 65535) | ((y & 65535) << 16),
                    )
                    shot("scrolled")
                    v.press(key.VK_RETURN)
                elif field == "IsEnabled":
                    v.click(1051, 516)
                    shot("toggle")
                    v.press(key.VK_HOME)
                    v.press(key.VK_RETURN)
                else:
                    ctrl(v, "A")
                    type_text(v, value)
                    v.press(key.VK_RETURN)
                shot(field + "-after")
                actual = saved()
                assert value in actual, actual
            for _ in range(3):
                v.command("undo")
                time.sleep(0.42)
            assert saved() == source.decode()
            v.close()
            assert p.wait(5) == 0


for theme in ["dark", "light"]:
    exercise(theme)
