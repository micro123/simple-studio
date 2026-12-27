"""Exercise workbench editing, draft language services and project transactions."""

import ctypes
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time
import uuid

import win32con as key
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text
from live_center import launch_center

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = map(lambda value: Path(value).resolve(), sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
repo = Path(__file__).resolve().parents[1]
home = Path(os.environ["STUDIO_PYTHON_HOME"])
build = exe.parent
sys.path.insert(0, str(build))
from native_gui_automation import Client


def shot(v, name):
    time.sleep(0.32)
    capture(v).save(out / (theme + "-" + name + ".png"))


def choose(text, result, command=False):
    time.sleep(0.24)
    v.click(26, 429 if command else 386)
    wait("命令面板" if command else "快速打开")
    time.sleep(0.2)
    type_text(v, text)
    wait(f"palette_bytes={len(text.encode())} selected=1")
    v.press(key.VK_RETURN)
    wait(result)
    time.sleep(0.24)


for theme in ("dark", "light"):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        project = shutil.copytree(repo / "examples/project", root / "project")
        main = project / "Main.gui"
        part = project / "Parts.gui"
        original = main.read_bytes() + b"// Heading " + b"x" * 240 + b"\n"
        main.write_bytes(original)
        prior = part.read_bytes()
        env = dict(
            os.environ,
            STUDIO_PYTHON=str(home / "python.exe"),
            PYTHONHOME=str(home),
            PYTHONUTF8="1",
            PATH=os.pathsep.join([str(home), str(build), os.environ["PATH"]]),
            XDG_STATE_HOME=tmp,
            STUDIO_BUTTON="@rename Heading ",
        )
        endpoint = "source-" + uuid.uuid4().hex
        with (
            launch_center(
                root,
                "lua" if theme == "light" else "python",
                build,
                env,
                project,
                endpoint=endpoint,
            ) as (p, _, trace, expect),
            Client.connect(
                "studio.project.center",
                endpoint,
                devtools=build
                / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            ) as client,
        ):
            (window,) = client.windows()
            v = View(p, "Simple Studio - Projects")
            time.sleep(0.35)
            v.click(553, 173)
            time.sleep(0.15)
            v.press(key.VK_END)
            type_text(v, "Caption")
            time.sleep(0.3)
            v.press(key.VK_RETURN)
            shot(v, "rename")
            expect(ready=True, report="Caption")
            assert main.read_bytes() == original and part.read_bytes() == prior
            v.click(883, 575)
            expect(status="已保存")
            assert (
                main.read_bytes().count(b"Caption {") == 2
                and b"// Heading " in main.read_bytes()
                and b"component Caption" in part.read_bytes()
            )
            v.click(764, 575)
            expect(status="已整体撤销")
            assert main.read_bytes() == original and part.read_bytes() == prior
            main.write_bytes(original.split(b"\n", 1)[1])

            def query(value):
                field = window.locator(automation_id="Query")
                field.wait("visible").set_value(value)
                field.wait(lambda n: n["value"] == value)
                window.locator(automation_id="Inspect").wait("enabled").invoke()

            query("import Heading")
            expect(ready=True, report="Parts.gui")
            shot(v, "import")
            v.click(883, 575)
            expect(status="已保存")
            assert main.read_bytes().startswith(b'import "Parts.gui";')
            query("references Heading")
            expect(status="匹配 3 处")
            for suffix in ("lua", "py", "cpp"):
                (project / ("math." + suffix)).write_bytes(b"sample42")
            window.locator(automation_id="SwitchTools").wait("enabled").invoke()
            time.sleep(0.32)
            shot(v, "replace")
            v.click(414, 337)
            time.sleep(0.22)
            type_text(v, "sample(42)")
            time.sleep(0.22)
            v.click(788, 337)
            time.sleep(0.22)
            type_text(v, r"total\1")
            time.sleep(0.3)
            v.click(731, 380)
            time.sleep(0.52)
            shot(v, "changes")
            expect(ready=True, report="total42")
            v.click(883, 575)
            expect(status="已保存")
            assert all(x.read_bytes() == b"total42" for x in project.glob("math.*"))
            v.click(764, 575)
            expect(status="已整体撤销")
            assert all(x.read_bytes() == b"sample42" for x in project.glob("math.*"))
            v.close()
            assert p.wait(8) == 0
        args = [exe, "--project", project, "--entry", "Main.gui", "--verbose"] + (
            ["--light"] if theme == "light" else []
        )
        sample = project / "sample.py"
        sample.write_bytes(b"import scale as s\nvalue=s.")
        (project / "scale.py").write_bytes(b"amplitude = 1\n")
        with launch(out / (theme + ".log"), args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.4)
            v.click(500, 225)
            ctrl(v, "M")
            wait("已折叠")
            shot(v, "fold")
            ctrl(v, "M")
            wait("已展开代码")
            ctrl(v, "K")
            wait("已定位配对括号")
            ctrl(v, "A")
            ctrl(v, "I")
            wait("已增加缩进")
            shot(v, "indent")
            v.command("undo")
            wait("dirty=0")
            choose("sample.py", "file=sample.py")
            v.press(key.VK_DOWN)
            v.press(key.VK_END)
            time.sleep(0.2)
            type_text(v, "ampl")
            time.sleep(0.3)
            ctrl(v, "J")
            wait("源码补全    amplitude")
            shot(v, "completion")
            v.press(key.VK_RETURN)
            wait("file=sample.py range=35-35")
            v.press(key.VK_LEFT)
            time.sleep(0.25)
            v.press(key.VK_F12)
            wait("语言服务定义    scale.py")
            shot(v, "definition")
            choose("sample.py", "file=sample.py")
            choose("格式化源码", "已格式化草稿", True)
            v.command("save")
            wait("已保存")
            assert (
                sample.read_bytes() == b"import scale as s\n\nvalue = s.amplitude\n"
            ), sample.read_bytes()
            type_text(v, "(")
            time.sleep(0.2)
            choose("静态诊断", "静态诊断    ", True)
            shot(v, "issues")
            v.command("undo")
            wait("dirty=0")
            v.close()
            assert p.wait(8) == 0
        with launch(out / (theme + "-reopen.log"), args) as (p, wait):
            wait("0 处待核对")
            v = View(p, "Simple Studio - Project")
            shot(v, "reopen")
            v.close()
            assert p.wait(8) == 0
