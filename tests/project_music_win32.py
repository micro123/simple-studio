"""Drive an opt-in simple-music build through the Windows Studio workbench."""

import ctypes
import json
import re
import sqlite3
import sys
import tempfile
import time
from contextlib import ExitStack
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from project_navigation_win32 import View, launch


def exercise(studio, profile, output):
    config = json.loads(profile.read_bytes())
    env = config["environment"]
    assert (
        env["SIMPLE_MUSIC_TESTING"]
        == env["SIMPLE_MUSIC_SILENT"]
        == env["SIMPLE_MUSIC_NATIVE_AUTOMATION"]
        == "1"
    )
    root = Path(env["SIMPLE_MUSIC_TEST_GUI_ROOT"])
    env["SIMPLE_MUSIC_TEST_DATA"] = str(output / "profile")
    script = Path(config["test"]).read_bytes()
    copy = output / "steps.py"
    copy.write_bytes(script)
    config["test"] = str(copy)
    candidate = output / "settings.json"
    candidate.write_text(json.dumps(config), encoding="utf-8")
    log = output / "run.log"
    args = [
        studio,
        "--project",
        root,
        "--entry",
        "Settings.gui",
        "--candidate",
        candidate,
        "--verbose",
    ]
    with launch(log, args) as (process, wait), ExitStack() as cleanup:
        wait("run=构建并启动")
        view = View(process, "Simple Studio - Project")

        def close():
            if process.poll() is None:
                view.close()
                process.wait(timeout=6)

        cleanup.callback(close)
        start = (root / "Settings.gui").read_bytes().index(b"ComboBox Output")
        view.press(key.VK_F11)
        wait("调试已连接")
        wait("已读取 1 个窗口")
        pid = int(re.search(rb"PID (\d+)", log.read_bytes()).group(1))
        app = View(SimpleNamespace(pid=pid), "simple-music · NativeGui")
        inspector = View(process, "Simple Studio - Inspector")
        _, _, width, height = win32gui.GetClientRect(app.window)
        app.click(width / app.scale - 158, 22)
        time.sleep(0.45)
        inspector.click(803, 111)
        wait("请在目标窗口点击控件")
        time.sleep(0.22)
        app.click(width / app.scale / 2, height / app.scale / 2 + 63)
        wait("当前子树")
        inspector.press(key.VK_F4)
        wait(f"file=Settings.gui range={start}-{start + 8}")
        wait("已定位  Settings.gui")
        view.command("stop_run")
        wait("候选已停止")
        view.press(key.VK_F2)
        wait("回归通过    3 步")
        wait("已读取 1 个窗口")
        view.command("stop_run")
        wait("候选已停止")
        copy.write_bytes(
            script.replace(b'"wait_visible", "Output"', b'"toggle", "Output"')
        )
        view.press(key.VK_F2)
        wait("第 3 步失败    Output  toggle    动作不可用")
        wait("已选择失败节点    Output")
        wait(f"file=Settings.gui range={start}-{start + 8}")
        wait("已定位  Settings.gui")
        inspector = View(process, "Simple Studio - Inspector")
        original = (root / "Settings.gui").read_bytes()
        view.press(key.VK_RIGHT)
        view.press(key.VK_BACK)
        wait("dirty=1")
        inspector.press(key.VK_F4)
        wait("工作台与运行时版本不同，保留当前草稿")
        view.command("undo")
        wait("dirty=0")
        assert (root / "Settings.gui").read_bytes() == original
        assert (output / "profile/config/library.sqlite3").is_file()
        print(
            "Player F11 pick, F4 source, F2 pass, failure navigation and stale draft checks passed"
        )


def volume_regression(studio, profile, output):
    config = json.loads(profile.read_bytes())
    env = config["environment"]
    root = Path(env["SIMPLE_MUSIC_TEST_GUI_ROOT"])
    data = output / "volume"
    env["SIMPLE_MUSIC_TEST_DATA"] = str(data)
    script = output / "volume.py"
    template = Path(config["test"]).read_text(encoding="utf-8")
    config["test"] = str(script)
    candidate = output / "volume.json"
    candidate.write_text(json.dumps(config), encoding="utf-8")
    start = (root / "Footer.gui").read_bytes().index(b"MusicVolume Volume")
    log = output / "volume.log"
    args = [
        studio,
        "--project",
        root,
        "--entry",
        "Footer.gui",
        "--candidate",
        candidate,
        "--verbose",
    ]
    with launch(log, args) as (process, wait):
        wait("run=构建并启动")
        view = View(process, "Simple Studio - Project")
        pids = set()

        def run(initial, target, expected):
            steps = [
                ("assert_range", "Volume", str(initial)),
                ("set_range_value", "Volume", str(target)),
                ("assert_range", "Volume", str(expected)),
            ]
            body = (
                "STEPS = [\n"
                + "".join(
                    "    (" + ", ".join(map(json.dumps, step)) + "),\n"
                    for step in steps
                )
                + "]"
            )
            script.write_text(
                re.sub(
                    r"STEPS = \[.*?\]",
                    lambda _: body,
                    template,
                    count=1,
                    flags=re.DOTALL,
                ),
                encoding="utf-8",
            )
            view.press(key.VK_F2)
            if expected != target:
                wait(
                    f"第 3 步失败    Volume  assert_range    预期 {expected}    实际 {target}"
                )
                wait("已选择失败节点    Volume")
                wait(f"file=Footer.gui range={start}-{start + 11}")
                wait("已定位  Footer.gui")
            else:
                wait("回归通过    3 步")
                wait("已读取 1 个窗口")
            pid = int(re.findall(rb"PID (\d+)", log.read_bytes())[-1])
            assert pid not in pids
            pids.add(pid)
            view.command("stop_run")
            wait("候选已停止")
            with sqlite3.connect(
                (data / "config/library.sqlite3").as_uri() + "?mode=ro", uri=True
            ) as db:
                row = db.execute("SELECT value FROM settings WHERE id=1").fetchone()
                assert json.loads(row[0])["volume"] == target
            db.close()

        run(65, 37, 37)
        run(37, 37, 38)
        run(37, 37, 37)
        run(37, 65, 65)
        view.close()
        assert process.wait(timeout=6) == 0
        print(
            "Volume change, relaunch, deliberate mismatch, source, correction and restore passed"
        )


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, profile = (Path(a).resolve() for a in sys.argv[1:])
    with tempfile.TemporaryDirectory(dir=studio.parent, prefix="s5-") as temp:
        exercise(studio, profile, Path(temp))
        volume_regression(studio, profile, Path(temp))
