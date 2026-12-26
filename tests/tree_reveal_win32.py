"""Exercise automatic tree expansion, scrolling and focus on an isolated desktop."""

import ctypes
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = (Path(arg).resolve() for arg in sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
source = (
    b"""import "Action.gui";
component Main {
    state visible: true;
    Panel Root {
        Width: 600; Height: 190; Gap: 8;
        Action Instance { }
        if state.visible { Button Dynamic { Text: "Dynamic"; Width: 150; Height: 36; } }
        Panel Group { Width: 230; Height: 90;
"""
    + b"".join(
        f'            TextBlock Item{i} {{ Visibility: "Collapsed"; }}\n'.encode()
        for i in range(10)
    )
    + b"""            Button Target { Text: "Target"; Height: 42; }
        }
    }
}
"""
)


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        page = root / "Main.gui"
        page.write_bytes(source)
        (root / "Action.gui").write_text(
            'component Action { Button { Text: "Instance"; Width: 145; Height: 40; } }'
        )
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.4)
                capture(v).save(out / f"{theme}-{name}.png")

            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1 ")
            shot("start")
            v.click(115, 204)
            wait("design=3 ")
            shot("dynamic")
            v.press(key.VK_DELETE)
            wait("动态结构或尚未发布的组件只读")
            v.click(135, 258)
            wait("design=5 ")
            v.press(key.VK_LEFT)
            wait("控件树    5 行")
            shot("folded")
            v.click(400, 245)
            wait("design=16 ")
            wait("控件树    16 行")
            shot("revealed")
            v.press(key.VK_UP)
            wait("design=15 ")
            v.press(key.VK_DOWN)
            wait("design=16 ")
            shot("focus")
            v.close()
            assert p.wait(6) == 0
        assert page.read_bytes() == source

    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/editing",
            Path(tmp) / "draft",
        )
        page = root / "Main.gui"
        original = page.read_bytes()
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}-draft.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.35)
            v.click(27, 330)
            wait("design=1 ")
            time.sleep(0.3)
            v.click(109, 178)
            wait("TextBlock  Heading")
            time.sleep(0.5)
            v.click(1040, 112)
            wait("预览变更")
            time.sleep(0.3)
            v.click(1040, 112)
            wait("2 个文件")
            time.sleep(0.45)
            capture(v).save(out / f"{theme}-draft-project.png")
            v.click(131, 454)
            wait("file=NewPart.gui")
            time.sleep(0.4)
            capture(v).save(out / f"{theme}-draft.png")
            v.click(135, 150)
            time.sleep(0.25)
            v.press(key.VK_DELETE)
            wait("动态结构或尚未发布的组件只读")
            v.close()
            time.sleep(0.4)
            v.command("discard")
            assert p.wait(6) == 0
        assert not (root / "NewPart.gui").exists()
        assert page.read_bytes() == original


for theme in ("dark", "light"):
    exercise(theme)
print("Tree selection, expansion and navigation passed in both themes")
