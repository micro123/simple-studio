import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
for kind, layout, start, end, token in [
    (
        "canvas",
        'Canvas { Width: 600; Height: 260; Button A { Canvas.X: 40; Canvas.Y: 20; Width: 100; Height: 40; Text: "A"; } Button B { Canvas.X: 200; Canvas.Y: 100; Width: 100; Height: 40; Text: "B"; } }',
        (422, 175),
        (580, 215),
        "Canvas.X: 200",
    ),
    (
        "insets",
        'Canvas Sheet { Width: 600; Height: 260; Padding: 6; Gap: 12; Button A { Margin: 4; Canvas.X: 40; Canvas.Y: 20; Width: 100; Height: 40; Text: "A"; } Button B { Canvas.X: 200; Canvas.Y: 100; Width: 100; Height: 40; Text: "B"; } }',
        (432, 185),
        (588, 205),
        "Canvas.X: 196",
    ),
    (
        "grid",
        'Grid { Width: 600; Height: 240; RowSpec: "*,*"; ColumnSpec: "*,*,*"; Button A { Grid.ColumnSpan: 2; Text: "A"; } }',
        (480, 185),
        (850, 300),
        "Grid.Column: 1",
    ),
    (
        "flex",
        'Row { Width: 600; Height: 120; Button A { Flex: 1; Text: "A"; } Button B { Flex: 1; Text: "B"; } }',
        (480, 185),
        None,
        "Flex: 2",
    ),
]:
    with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
        page = Path(tmp) / "Main.gui"
        page.write_text("component Main { " + layout + " }")
        before = page.read_bytes()
        with launch(
            exe.parent / "snap.log",
            [exe, "--project", tmp, "--entry", "Main.gui", "--verbose"]
            + (["--light"] if kind == "insets" else []),
        ) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.45)
            v.click(274, 72)
            wait("mode=canvas")
            time.sleep(0.6)
            capture(v).save(exe.parent / f"{kind}-start.png")
            if end:
                for m, (x, y) in [
                    (key.WM_LBUTTONDOWN, start),
                    (key.WM_MOUSEMOVE, end),
                    (key.WM_LBUTTONUP, end),
                ]:
                    win32gui.PostMessage(
                        v.window,
                        m,
                        int(m != key.WM_LBUTTONUP),
                        round(x * v.scale) | (round(y * v.scale) << 16),
                    )
                    time.sleep(0.38)
                    if m == key.WM_MOUSEMOVE:
                        capture(v).save(exe.parent / f"{kind}-guide.png")
                        if kind == "insets":
                            wait("放入 Sheet  相邻 16  内距 6  外距 4  间距 12")
            else:
                v.click(*start)
                time.sleep(0.4)
                v.click(26, 429)
                for term in ["选区属性", "弹性权重 2"]:
                    time.sleep(0.45)
                    for c in term:
                        win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
                    time.sleep(0.35)
                    v.press(key.VK_RETURN)
            time.sleep(0.6)
            capture(v).save(exe.parent / f"{kind}-result.png")
            v.command("save")
            time.sleep(0.45)
            assert page.read_text().count(token) > before.decode().count(token), (
                page.read_text()
            )
            v.command("undo")
            time.sleep(0.5)
            v.command("save")
            time.sleep(0.4)
            assert page.read_bytes() == before
            v.close()
            assert p.wait(5) == 0
