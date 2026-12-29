"""Exercise independent preview, staged documents and restart on a Windows desktop."""

import ctypes
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as key
import win32event
import win32gui
import win32process
from project_navigation_win32 import View, launch


def preview_window(log, title="Simple Studio - Preview / Main"):
    pid = int(re.findall(r"preview_pid=(\d+)", log.read_text(encoding="utf-8"))[-1])
    windows = []

    def match(hwnd, _):
        if (
            win32process.GetWindowThreadProcessId(hwnd)[1] == pid
            and win32gui.GetWindowText(hwnd) == title
        ):
            windows.append(hwnd)

    win32gui.EnumWindows(match, None)
    (window,) = windows
    return window, pid


def preview_studio(exe, log):
    ui = Path(__file__).resolve().parents[1] / "ui"
    args = [exe, "--project", ui, "--entry", "Workbench.gui", "--verbose"]
    state = log.parent / "state"
    with launch(log, args, env=dict(os.environ, XDG_STATE_HOME=str(state))) as (
        process,
        wait,
    ):
        wait("file=Workbench.gui")
        view = View(process, "Simple Studio - Project")
        # F7 runs the embedded canvas. F10 still opens the alternate native window.
        view.press(key.VK_F7)
        wait("运行 · 属性    Grid  Shell")
        (trace,) = (state / "simple-studio/preview").glob("*.jsonl")
        frames = [
            json.loads(line) for line in trace.read_text(encoding="utf-8").splitlines()
        ]
        assert any(
            item["event"] == "canvas_mapped"
            and item["component"] == "Main"
            and (item["width"], item["height"]) == (1080, 740)
            and item["pid"] != process.pid
            for item in frames
        )
        view.press(key.VK_F10)
        wait("预览已显示    Main  920 × 560")
        window, pid = preview_window(log, "Simple Studio - Project")
        assert pid != process.pid
        scale = ctypes.windll.user32.GetDpiForWindow(window) / 96
        # At 920 dp the right-side commands reach into the old 202 dp probe.
        x, y = win32gui.ClientToScreen(window, (round(100 * scale), round(26 * scale)))
        assert (
            win32gui.SendMessage(
                window, key.WM_NCHITTEST, 0, (x & 65535) | ((y & 65535) << 16)
            )
            == key.HTCAPTION
        )
        view.close()
        assert process.wait(timeout=5) == 0
        assert not win32gui.IsWindow(window)


def check_invalid_inputs(host, root):
    profile = root / "Main.preview.json"
    config = json.loads(profile.read_text(encoding="utf-8"))

    def rejected(entry, reason):
        result = subprocess.run(
            [host, "--snapshot", root, "--project", root, "--entry", entry],
            capture_output=True,
            timeout=5,
            check=False,
        )
        output = result.stdout.decode("utf-8")
        assert (
            result.returncode == 1 and reason in output and "READY" not in output
        ), output

    rejected("../Outside.gui", "需要项目内")
    for bad, reason in [
        (dict(config, definitions="../External.json"), "需要项目内的普通文件"),
        (dict(config, catalog="unknown.json"), "翻译目录需要 definitions"),
        (dict(config, alternate=3), "alternate 需要 JSON 对象"),
    ]:
        profile.write_text(json.dumps(bad), encoding="utf-8")
        rejected("Main.gui", reason)
    profile.write_text('{"sample": {}, "sample": {}}', encoding="utf-8")
    rejected("Main.gui", "键名不能重复")
    profile.write_text(
        json.dumps(dict(config, font_file="../Outside.ttf")), encoding="utf-8"
    )
    rejected("Main.gui", "需要项目内的字体")
    profile.write_text(json.dumps(dict(config, width=0)), encoding="utf-8")
    rejected("Main.gui", "Preview width")
    profile.write_text(json.dumps(config), encoding="utf-8")
    (root / "Main.gui").write_text(
        'import "../Outside.gui"; component Main { Panel {} }', encoding="utf-8"
    )
    rejected("Main.gui", "Import outside project")


def exercise(exe, root, font):
    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
    log = root / "preview.log"
    profile = root / "Main.preview.json"
    config = json.loads(profile.read_text(encoding="utf-8"))
    original = {file: file.read_bytes() for file in root.glob("*.gui")}
    with launch(log, args) as (process, wait):
        wait("1 处待核对")
        view = View(process, "Simple Studio - Project")
        view.press(key.VK_F7)
        wait("预览失败")
        wait("LevelStrip")
        wait("Meter.gui:2:5")
        # The built-in host must be able to retry a repaired project, too.
        part = root / "Meter.gui"
        part.write_bytes(original[part].replace(b"LevelStrip", b"Slider"))
        view.press(key.VK_F5)
        wait("0 处待核对")
        view.press(key.VK_F7)
        wait("运行 · 属性    Panel  Dashboard")
        view.close()
        assert process.wait(timeout=5) == 0

    part.write_bytes(original[part])
    args.extend(
        ["--light", "--preview-host", exe.with_name("studio-level-preview.exe")]
    )
    with launch(log, args) as (process, wait):
        wait("1 处待核对")
        view = View(process, "Simple Studio - Project")
        view.click(356, 72)
        wait("panels=POI")
        view.command("preview")
        wait("0 处待核对")
        wait("预览已显示    Main  520 × 288 dp  zh-CN")
        window, pid = preview_window(log)
        assert pid != process.pid and win32gui.IsWindowVisible(window)
        # Preview snapshots and forwarded input belong to the private runtime directory.
        assert not list(root.glob("studio-preview-*"))
        # Registration republishes the tree after READY. Allow the new rows to
        # render before clicking Meter.gui below Main.gui and Main.preview.json.
        time.sleep(0.25)
        view.click(145, 198)
        wait("file=Meter.gui range=0-0")
        view.click(356, 72)
        wait("panels=POI")
        view.press(key.VK_F9)
        wait("panels=PO-")
        view.click(104, 419)
        wait("项目控件  LevelStrip")
        view.press(key.VK_F6)
        view.press(key.VK_RIGHT)
        view.press(key.VK_BACK)
        wait("Meter.gui    未保存")
        wait("等待更新")
        view.press(key.VK_F7)
        wait("预览失败")
        wait("LevelStri ")
        wait("Meter.gui:2:5")
        assert not win32gui.IsWindow(window)
        view.command("undo")
        wait("Meter.gui    与保存版本一致")
        view.press(key.VK_F7)
        wait("预览已显示")
        # Two simultaneous unsaved documents must survive a failed startup and a crash.
        # Shorten the instance name "Level" to "evel".
        view.press(key.VK_RIGHT)
        view.press(key.VK_DELETE)
        wait("Meter.gui    未保存")
        view.click(415, 106)
        wait("file=Main.gui")
        # Remove a single indentation space from the entry.
        for _ in range(3):
            view.press(key.VK_DOWN)
        view.press(key.VK_HOME)
        view.press(key.VK_DELETE)
        wait("Main.gui    未保存")
        profile.write_text(
            json.dumps(dict(config, sample={"value": "bad"})), encoding="utf-8"
        )
        view.press(key.VK_F7)
        wait("预览失败")
        wait("Sample must be an object")
        shutil.copyfile(font, root / "Project.ttf")
        config.update(font_file="Project.ttf", font_family="Demo", width=560)
        profile.write_text(json.dumps(config), encoding="utf-8")
        view.press(key.VK_F7)
        wait("预览已显示    Main  560 × 288 dp  zh-CN  Project.ttf")
        window, pid = preview_window(log)
        handle = win32api.OpenProcess(
            key.PROCESS_TERMINATE | key.SYNCHRONIZE, False, pid
        )
        try:
            win32api.TerminateProcess(handle, 37)
            assert win32event.WaitForSingleObject(handle, 5000) == 0
        finally:
            handle.Close()
        wait("预览进程异常退出（37）")
        view.press(key.VK_F7)
        wait("预览已显示")
        window, next_pid = preview_window(log)
        assert next_pid != pid
        view.command("stop_preview")
        wait("预览已停止")
        assert not win32gui.IsWindow(window)
        view.close()
        wait("有 2 份未保存的文档")
        view.command("cancel")
        wait("已取消关闭")
        view.command("undo")
        wait("Main.gui    与保存版本一致")
        view.click(573, 106)
        wait("Meter.gui    未保存")
        view.command("undo")
        wait("Meter.gui    与保存版本一致")
        view.press(key.VK_F7)
        wait("预览已显示")
        window, _ = preview_window(log)
        win32gui.PostMessage(window, key.WM_CLOSE, 0, 0)
        wait("预览窗口已关闭")
        view.press(key.VK_F7)
        wait("预览已显示")
        window, _ = preview_window(log)
        view.close()
        assert process.wait(timeout=5) == 0
        assert not win32gui.IsWindow(window)
        assert all(path.read_bytes() == source for path, source in original.items())


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=studio.parent, prefix="preview 项目 ") as temp:
        project = Path(temp)
        shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/preview-project",
            project,
            dirs_exist_ok=True,
        )
        os.environ["TMP"] = os.environ["TEMP"] = str(project)
        preview_studio(studio, project / "shell.log")
        exercise(studio, project, Path(sys.argv[2]))
        check_invalid_inputs(studio.with_name("studio-level-preview.exe"), project)
        assert not list(project.glob("studio-preview-*"))
    print(
        "Project preview, control registration, drafts, font, failure recovery and child cleanup passed"
    )
