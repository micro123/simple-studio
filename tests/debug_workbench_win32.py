"""Drive both action engines, fault localization and real window diagnostics."""

import ctypes
import os
from pathlib import Path
import sys
import tempfile
import subprocess
import time

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text
from live_center import launch_center

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = map(lambda value: Path(value).resolve(), sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
repo = Path(__file__).resolve().parents[1]
home = Path(os.environ["STUDIO_PYTHON_HOME"])
build = exe.parent
os.environ["STUDIO_BUILD"] = str(build)


def shot(name):
    time.sleep(0.4)
    capture(v).save(out / (lang + "-" + name + ".png"))


def command(text, result):
    time.sleep(0.26)
    v.click(26, 429)
    wait("命令面板")
    time.sleep(0.2)
    type_text(v, text)
    wait(f"palette_bytes={len(text.encode())} selected=1")
    v.press(key.VK_RETURN)
    wait(result)
    time.sleep(0.28)


def query(text):
    v.click(607, 495)
    time.sleep(0.23)
    ctrl(v, "A")
    type_text(v, text)
    time.sleep(0.28)


for lang, ext, lines, stop, second, exception in [
    ("lua", "lua", "75,76", 75, 76, 31),
    ("python", "py", "140,142", 140, 142, 98),
]:
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        project = root / "books"
        os.environ.update(XDG_STATE_HOME=tmp, XDG_DATA_HOME=tmp)
        tool = [home / "python.exe", "-B", repo / "tools/studio_project.py"]
        subprocess.run(
            [*tool, "new", project, lang, "ledger", "--apply"],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        page = project / "Main.gui"
        before = page.read_bytes()
        args = [exe, "--project", project, "--entry", "Main.gui", "--verbose"] + (
            ["--light"] if lang == "python" else []
        )
        source = "books." + ext
        with launch(out / (lang + ".log"), args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            command("动作调试", "构建、输出与动作调试")
            query(f"add {lines} [] | self.draft,self.window")
            v.click(630, 457)
            wait(f"暂停    {source}:{stop}")
            shot("break")
            v.click(815, 457)
            wait(f"暂停    {source}:{second}")
            command("调试逐过程", f"暂停    {source}:{second + 1}")
            shot("watch")
            if lang == "python":
                v.click(725, 457)
                wait("暂停    books.py:130")
                shot("stack")
            v.click(815, 457)
            wait("动作执行完成")
            query(f'reload_rules {exception} ["?"] | source')
            v.click(630, 457)
            wait(f"暂停    {source}:{exception}")
            v.click(815, 457)
            wait("LuaError" if lang == "lua" else "SyntaxError")
            shot("exception")
            v.click(1012, 457)
            wait("项目问题列表")
            shot("issues")
            v.press(key.VK_RETURN)
            wait(f"{source}:{exception}")
            v.click(914, 457)
            wait("动作调试已停止")
            query("Summary")
            command("运行取样", "运行取样完成")
            shot("sample")
            v.close()
            assert p.wait(8) == 0

        if lang == "lua":
            model = project / source
            baseline = model.read_bytes()
            model.write_bytes(b"?" + baseline)
            with launch(out / "script.log", args) as (p, wait):
                wait("file=Main.gui")
                v = View(p, "Simple Studio - Project")
                command("运行取样", "运行取样失败    books.lua:1")
                shot("script")
                v.press(key.VK_HOME)
                time.sleep(0.15)
                v.press(key.VK_DELETE)
                wait("dirty=1")
                v.command("save")
                wait("已保存")
                assert model.read_bytes() == baseline
                command("运行取样", "运行取样完成")
                v.close()
                assert p.wait(8) == 0
            for name, old, new in [
                ("binding", b"script.summary", b"script.unknown"),
                ("resource", b"script.summary", b'resource("absent")'),
                ("syntax", b"component Main", b"component Main ?"),
            ]:
                page.write_bytes(before.replace(old, new, 1))
                # The workbench accepts a broken draft but starts from a parsed entry.
                if name == "syntax":
                    result = subprocess.run(
                        [*tool, "diagnose", project], capture_output=True, timeout=15
                    )
                    assert (
                        result.returncode != 0
                        and b'STUDIO_BUILD ["Main.gui", 3' in result.stderr
                    ), result.stderr
                    page.write_bytes(before)
                with launch(out / (name + ".log"), args) as (p, wait):
                    wait("file=Main.gui")
                    v = View(p, "Simple Studio - Project")
                    if name == "syntax":
                        time.sleep(0.32)
                        v.click(517, 220)
                        type_text(v, "?")
                        wait("dirty=1")
                        command("项目问题列表", "项目问题列表")
                        shot("syntax")
                        v.press(key.VK_ESCAPE)
                        time.sleep(0.25)
                        v.command("undo")
                        wait("dirty=0")
                    else:
                        command("运行取样", "运行取样失败    Main.gui:12")
                        shot(name)
                        original = before.decode().splitlines()[11]
                        type_text(v, original)
                        wait("dirty=1")
                        time.sleep(0.25)
                        v.command("save")
                        wait("已保存")
                        assert page.read_bytes() == before
                        v.click(1012, 457)
                        wait("没有当前版本的问题")
                    command("运行取样", "运行取样完成")
                    v.close()
                    assert p.wait(8) == 0
        env = dict(
            os.environ,
            STUDIO_PYTHON=str(home / "python.exe"),
            PYTHONHOME=str(home),
            PYTHONUTF8="1",
            PATH=os.pathsep.join([str(home), str(build), os.environ["PATH"]]),
            STUDIO_BUTTON="@inspect Summary",
        )
        with launch_center(root, lang, build, env, project) as (p, _, trace, expect):
            v = View(p, "Simple Studio - Projects")
            time.sleep(0.4)
            v.click(900, 173)
            expect(report="字号 18")
            shot("runtime")
            assert (
                "求值" in trace.values["report"]
                and "on_start" in trace.values["report"]
            )
            v.close()
            assert p.wait(9) == 0
            time.sleep(0.25)
            assert not win32gui.FindWindow(None, "Books Main")
