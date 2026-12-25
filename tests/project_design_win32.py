"""Select, insert, move, delete, undo and reopen real Studio documents."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio = Path(sys.argv[1]).resolve()
source = (
    Path(__file__).resolve().parents[1] / "examples/editing/Main.gui"
).read_bytes()
with tempfile.TemporaryDirectory(dir=studio.parent) as temp:
    root = Path(temp)
    page = root / "Main.gui"
    for light in (False, True):
        page.write_bytes(source)
        args = [studio, "--project", root, "--entry", "Main.gui", "--verbose"]
        if light:
            args.append("--light")
        with launch(root / "design.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.25)
            v.click(27, 330)
            wait("design=1 设计    Panel")
            time.sleep(0.2)
            v.click(383, 195)
            offset = source.index(b"Button Action")
            wait(f"range={offset}-{offset + 6}")
            wait("panel=Text   ·   常规")
            wait("design=3 设计    Button  Action")
            time.sleep(0.25)
            v.click(110, 178)
            wait("panel=FontSize   ·   样式")
            wait("design=2 设计    TextBlock  Heading")
            time.sleep(0.2)
            v.click(110, 152)
            wait("design=1 设计    Panel")
            time.sleep(0.25)
            v.click(268, 116)
            wait("dirty=1")
            wait("design=4 设计    Button  Button1")
            time.sleep(0.25)
            v.click(106, 355)
            wait("design=3 设计    Button  Button1")
            time.sleep(0.25)
            v.click(180, 355)
            wait("design=4 设计    Button  Button1")
            time.sleep(0.25)
            v.click(255, 355)
            wait("design=1 设计    Panel  Dashboard")
            wait("nodes=3")
            time.sleep(0.25)
            v.command("undo")
            wait("nodes=4")
            time.sleep(0.25)
            v.command("undo")
            wait("nodes=4")
            assert page.read_bytes() == source
            time.sleep(0.3)
            v.command("save")
            wait("已保存")
            saved = page.read_bytes()
            assert saved.index(b"Button Button1") < saved.index(b"Button Action")
            v.close()
            assert p.wait(5) == 0
        with launch(root / "reopen.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.25)
            v.click(27, 330)
            wait("nodes=4")
            time.sleep(0.2)
            v.click(383, 195)
            wait("design=3 设计    Button  Button1")
            time.sleep(0.25)
            v.click(27, 330)
            wait("panel=Button.Text")
            v.close()
            assert p.wait(5) == 0 and page.read_bytes() == saved
    dynamic = source.replace(b"Button Action {", b"if true { Button Action {").replace(
        b"Width: 132;", b"Width: 132; }"
    )
    page.write_bytes(dynamic)
    with launch(root / "dynamic.log", args) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        time.sleep(0.25)
        v.click(27, 330)
        wait("design=1")
        time.sleep(0.25)
        v.click(107, 205)
        wait("动态结构只读")
        v.press(key.VK_DELETE)
        v.close()
        assert p.wait(5) == 0 and page.read_bytes() == dynamic
print(
    "Both themes passed design selection, structural transactions, undo, reopen and dynamic refusal"
)
