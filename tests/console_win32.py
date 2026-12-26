"""Check mixed C++ diagnostics, a real repair and Python stepping in one Studio process."""

import ctypes
import json
import os
from pathlib import Path
from types import SimpleNamespace
import subprocess
import sys
import tempfile
import time

import win32con as key
import win32gui
import win32process
from project_navigation_win32 import View, capture, foreground, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = map(lambda p: Path(p).resolve(), sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
repo = Path(__file__).resolve().parents[1]
os.environ["STUDIO_BUILD"] = str(exe.parent)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root = Path(tmp) / "project"
    root.mkdir()
    state = Path(tmp) / "state"
    os.environ.update(XDG_STATE_HOME=str(state), XDG_DATA_HOME=str(Path(tmp) / "data"))
    subprocess.run(
        [
            sys.executable,
            "-B",
            repo / "tools/studio_project.py",
            "new",
            root,
            "mixed",
            "ledger",
            "--apply",
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    assert json.loads((state / "simple-studio/recent.json").read_bytes()) == [str(root)]
    source = root / "native/service.cpp"
    original = source.read_bytes()
    source.write_bytes(b"#error repair\n" + original)
    workspace = root / "test.workspace"
    args = [exe, "--verbose", "--workspace", workspace]
    with launch(
        out / "console.log",
        args + ["--project", root, "--entry", "Main.gui", "--light"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def shot(name):
            time.sleep(0.35)
            capture(v).save(out / f"{name}.png")

        def build(result):
            v.click(534, 457)
            wait("正在执行    构建")
            end = time.monotonic() + 120
            while time.monotonic() < end and p.poll() is None:
                if result.encode() in (out / "console.log").read_bytes():
                    break
                time.sleep(0.25)
            wait(result)

        time.sleep(0.4)
        v.click(27, 330)
        wait("design=1 ")
        page = root / "Main.gui"
        before = page.read_bytes()
        time.sleep(0.45)
        v.click(1034, 360)
        wait("子项间距 15 dp")
        shot("design")
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == before.replace(b"Gap: 14;", b"Gap: 15;", 1)

        def choose(query, result, command=False):
            time.sleep(0.3)
            v.click(26, 429 if command else 386)
            wait("命令面板" if command else "快速打开")
            time.sleep(0.25)
            type_text(v, query)
            wait(f"palette_bytes={len(query.encode())} selected=1")
            v.press(key.VK_RETURN)
            wait(result)
            time.sleep(0.35)

        choose("service.cpp", r"file=native\service.cpp")
        wait("tabs=2")
        time.sleep(0.35)
        v.click(27, 207)
        wait("panels=PO-")
        time.sleep(0.3)
        choose("动作调试", "构建、输出与动作调试", True)
        v.click(420, 457)
        wait("检查完成")
        choose("Main.gui", "file=Main.gui")
        build("构建失败    native/service.cpp:1")
        assert any(
            r"file=native\service.cpp range=0-13" in line and "tabs=2 " in line
            for line in (out / "console.log").read_text(encoding="utf8").splitlines()
        )
        shot("error")
        v.press(key.VK_DELETE)
        wait("dirty=1")
        v.press(key.VK_DELETE)
        time.sleep(0.3)
        v.command("save")
        wait("已保存")
        assert source.read_bytes() == original
        build("构建完成")
        shot("built")
        if not os.getenv("STUDIO_ISOLATED_DESKTOP"):
            assert not win32gui.FindWindow(None, "Books Main")
            home = Path(os.environ["STUDIO_PYTHON_HOME"])
            with launch(
                out / "app.log",
                [
                    home / "python.exe",
                    "-B",
                    repo / "tools/studio_project.py",
                    "run",
                    root,
                    "--diagnostics",
                    "--observe",
                    "message",
                ],
                env=dict(
                    os.environ,
                    PYTHONHOME=str(home),
                    PATH=os.pathsep.join(
                        (str(home), str(exe.parent), os.environ["PATH"])
                    ),
                ),
            ) as (run, frame):
                frame('"kind":"frame"')
                hwnd = win32gui.FindWindow(None, "Books Main")
                main = View(
                    SimpleNamespace(pid=win32process.GetWindowThreadProcessId(hwnd)[1]),
                    "Books Main",
                )
                try:
                    with foreground(main):
                        main.click(445, 467)
                        frame("结余 3,122")
                        time.sleep(0.4)
                        capture(main).save(out / "books.png")
                    with foreground(v, (round(225 * v.scale), round(24 * v.scale))):
                        shot("back")
                    with foreground(main):
                        main.close()
                    assert run.wait(10) == 0
                finally:
                    if win32gui.IsWindow(hwnd):
                        main.close()
                        run.wait(8)
                with foreground(v, (round(225 * v.scale), round(24 * v.scale))):
                    shot("return")
        v.click(600, 496)
        type_text(v, "add 140")
        time.sleep(0.35)
        v.click(630, 457)
        wait("暂停    books.py:140")
        v.click(725, 457)
        wait("暂停    books.py:142")
        shot("step")
        v.click(815, 457)
        wait("动作执行完成")
        v.click(640, 495)
        v.press(key.VK_END)
        for _ in "add 140":
            v.press(key.VK_BACK)
        type_text(v, 'reload_rules 98 ["?"]')
        time.sleep(0.3)
        v.click(630, 457)
        wait("暂停    books.py:98")
        v.click(815, 457)
        wait("SyntaxError")
        shot("exception")
        v.close()
        assert p.wait(6) == 0
    saved = json.loads(workspace.read_bytes())
    assert saved["recent"][0] == "books.py" and len(saved["documents"]) == 3
    selection = saved["views"]["books.py"]
    assert selection["anchor"] != selection["caret"] and selection["y"] > 0
    with launch(out / "restore.log", args) as (p, wait):
        wait("file=books.py")
        v = View(p, "Simple Studio - Project")
        shot("restored")
        v.close()
        assert p.wait(6) == 0
    restored = json.loads(workspace.read_bytes())
    assert restored["views"] == saved["views"]
    assert restored["layout"] == saved["layout"]
print("Mixed build, source repair, stepping, exception and console restore passed")
