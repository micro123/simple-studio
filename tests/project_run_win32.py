"""Exercise the S4 CMake candidate and D7 workflow on an interactive Windows desktop."""

import ctypes
import json
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
import win32process
from project_navigation_win32 import View, launch


def exercise(studio, profile, root, light):
    log = root / "workbench.log"
    script = root / "steps.py"
    candidate = root / "run.json"
    config = json.loads(profile.read_bytes())
    original = Path(config["test"]).read_bytes()
    script.write_bytes(original)
    config["test"] = script.as_posix()

    def configure(**overrides):
        candidate.write_text(json.dumps(config | overrides), encoding="utf-8")

    def target_window():
        pid = int(re.findall(rb"PID (\d+)", log.read_bytes())[-1])
        matches = []

        def collect(hwnd, _):
            if (
                win32process.GetWindowThreadProcessId(hwnd)[1] == pid
                and win32gui.GetWindowText(hwnd) == "Source fixture"
            ):
                matches.append(hwnd)

        win32gui.EnumWindows(collect, None)
        (target,) = matches
        return target

    configure()
    args = [
        studio,
        "--verbose",
        "--project",
        root,
        "--entry",
        "Main.gui",
        "--candidate",
        candidate,
    ]
    if light:
        args.append("--light")
    with launch(log, args) as (process, wait):
        wait("run=构建并启动")
        view = View(process, "Simple Studio - Project")
        # An unrelated running instance must remain untouched.
        with launch(
            root / "existing.log",
            [config["executable"], root / "Main.gui", "--studio-run"],
        ) as (other, ready):
            ready("ready")
            view.press(key.VK_F2)
            wait("端点属于其他进程")
            assert other.poll() is None
            assert "已连接构建候选" not in log.read_text(encoding="utf8")
        view.command("run_tests")
        wait("回归通过    5 步", "应用 ", "SDK ", "资源 ", "已读取 1 个窗口")
        initial = re.search(
            rb"SDK ([a-f0-9]{12}).+?([a-f0-9]{12}) ", log.read_bytes()
        ).groups()
        target = target_window()
        assert "已连接构建候选" in log.read_text(encoding="utf8")
        separate = win32gui.FindWindow(None, "Simple Studio - Inspector")
        assert (
            not separate
            or win32process.GetWindowThreadProcessId(separate)[1] != process.pid
        )
        time.sleep(0.3)
        view.command("stop_run")
        wait("候选已停止")
        assert not win32gui.IsWindow(target)

        # A failed build must not fall back to the executable from the previous run.
        configure(target="studio-nonexistent-target")
        view.press(key.VK_F11)
        wait("构建失败")
        assert log.read_bytes().count(b"ready") == 1
        configure()
        script.write_bytes(original.replace(b'"45"', b'"40"'))
        view.press(key.VK_F2)
        wait("第 5 步失败    Gain  assert_range    预期 40    实际 45")
        wait("已选择失败节点    Gain")
        start = (root / "Mixer.gui").read_bytes().index(b"Slider")
        wait(f"file=Mixer.gui range={start}-{start + 6}")
        wait("Mixer.gui:5:9")
        win32gui.PostMessage(target_window(), key.WM_CLOSE, 0, 0)
        wait("候选已退出    退出码 0")

        script.write_bytes(original.replace(b'"45"', b'"invalid"'))
        view.press(key.VK_F2)
        wait("回归数值无效")
        script.write_bytes(original.replace(b'"45"', b'"40"'))
        view.press(key.VK_F2)
        wait("正在执行回归步骤")
        view.command("stop_run")
        wait("任务已停止")
        # Build the on-disk version while a draft is still open.
        source = root / "Mixer.gui"
        saved = source.read_bytes()
        view.press(key.VK_RIGHT)
        view.press(key.VK_BACK)
        wait("dirty=1")
        source.write_bytes(saved.replace(b"Monitor input", b"Monitor output"))
        view.press(key.VK_F11)
        wait("dirty=1")
        wait("调试已连接", "已读取 1 个窗口")
        time.sleep(0.3)
        latest = re.findall(rb"SDK ([a-f0-9]{12}).+?([a-f0-9]{12}) ", log.read_bytes())[
            -1
        ]
        assert latest[0] == initial[0] and latest[1] != initial[1]
        assert source.read_bytes() == saved.replace(b"Monitor input", b"Monitor output")
        source.write_bytes(saved)
        view.command("undo")
        wait("dirty=0")
        target = target_window()
        view.close()
        assert process.wait(timeout=6) == 0
        assert not win32gui.IsWindow(target)


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, profile = (Path(arg).resolve() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(dir=studio.parent, prefix="候选 项目 ") as temp:
        project = Path(temp)
        shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/run-project",
            project,
            dirs_exist_ok=True,
        )
        for light in (False, True):
            exercise(studio, profile, project, light)
    print(
        "CMake build, debug, regression, source navigation and shutdown passed in both themes"
    )
