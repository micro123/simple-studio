"""Check mixed C++ diagnostics, a real repair and Python stepping in one Studio process."""

import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = map(lambda p: Path(p).resolve(), sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
repo = Path(__file__).resolve().parents[1]
os.environ["STUDIO_BUILD"] = str(exe.parent)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root = Path(tmp)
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
    source = root / "native/service.cpp"
    original = source.read_bytes()
    source.write_bytes(b"#error repair\n" + original)
    shutil.copyfile(repo / "examples/ledger/ledger.py", root / "ledger.py")
    app = json.loads((root / "app.json").read_bytes())
    app["script"]["entry"] = "ledger.py"
    (root / "app.json").write_text(json.dumps(app))
    manifest = json.loads((root / "assets.json").read_bytes())
    manifest["files"].append({"source": "ledger.py", "path": "ledger.py"})
    (root / "assets.json").write_text(json.dumps(manifest))
    workspace = root / "test.workspace"
    os.environ["XDG_STATE_HOME"] = str(root / "state")
    args = [exe, "--verbose", "--workspace", workspace]
    with launch(
        out / "console.log",
        args + ["--project", root, "--entry", "Main.gui", "--light"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def write(s):
            for c in s:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)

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
        v.click(26, 429)
        wait("命令面板")
        time.sleep(0.25)
        write("动作调试")
        wait("palette_bytes=12 selected=1")
        v.press(key.VK_RETURN)
        wait("构建、输出与动作调试")
        time.sleep(0.45)
        v.click(420, 457)
        wait("检查完成")
        build("构建失败    native/service.cpp:1")
        assert "file=native/service.cpp range=0-13" in (out / "console.log").read_text(
            encoding="utf8"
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
        v.click(600, 496)
        write("add 36")
        time.sleep(0.35)
        v.click(630, 457)
        wait("暂停    ledger.py:36")
        v.click(725, 457)
        wait("暂停    ledger.py:37")
        shot("step")
        v.click(815, 457)
        wait("动作执行完成")
        v.click(640, 495)
        v.press(key.VK_END)
        for _ in "add 36":
            v.press(key.VK_BACK)
        write('edit 45 ["missing"]')
        time.sleep(0.3)
        v.click(630, 457)
        wait("暂停    ledger.py:45")
        v.click(815, 457)
        wait("KeyError")
        shot("exception")
        v.close()
        assert p.wait(6) == 0
    with launch(out / "restore.log", args) as (p, wait):
        wait("file=ledger.py")
        v = View(p, "Simple Studio - Project")
        shot("restored")
        v.close()
        assert p.wait(6) == 0
print("Mixed build, source repair, stepping, exception and console restore passed")
