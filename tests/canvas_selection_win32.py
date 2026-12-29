"""Verify the shared canvas and maximized Studio frame on a Windows desktop."""

import ctypes
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as key
import win32file
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch


def exercise(studio, output, light):
    project = output / "counter"
    shutil.copytree(Path(__file__).resolve().parents[1] / "examples/counter", project)
    original = (project / "Main.gui").read_bytes()
    args = [studio, "--project", project, "--entry", "Main.gui", "--verbose"]
    workspace = output / "test.workspace"
    args.extend(["--workspace", workspace])
    if light:
        args.append("--light")
    env = dict(os.environ, XDG_STATE_HOME=str(output / "state"))
    with launch(output / "studio.log", args, env=env) as (process, wait):
        wait("file=Main.gui", "mode=canvas", "预览已显示")
        view = View(process, "Simple Studio - Project")
        hwnd = view.window
        scale = view.scale
        time.sleep(0.3)
        # Non-GUI files use the editor. Returning to the GUI tab restores its canvas.
        view.click(27, 90)
        wait("panels=P-I")
        view.click(145, 262)
        wait("file=counter.lua", "type=LUA")
        view.click(360, 106)
        wait("file=Main.gui", "mode=canvas")
        view.click(315, 72)
        wait("mode=split", "design=1 编辑    Panel  Root")
        time.sleep(0.3)
        # Compare only the page, excluding focus borders, scroll bars and editor caret.
        area = tuple(round(v * scale) for v in (310, 178, 664, 393))

        def page():
            return capture(view).crop(area)

        def expect_frame(reference):
            deadline = time.monotonic() + 4
            while time.monotonic() < deadline:
                if ImageChops.difference(page(), reference).getbbox() is None:
                    return
                time.sleep(0.05)
            raise AssertionError("The worker did not repaint the selected control")

        view.click(154, 261)
        wait("design=4 编辑    Button  Increment")
        time.sleep(0.35)
        button = page()
        view.click(344, 248)
        wait("design=3 编辑    TextBlock  Count")
        time.sleep(0.35)
        number = page()
        assert ImageChops.difference(number, button).getbbox()

        # VK_PROCESSKEY has no logical key. A timer failure here used to leave
        # the tree and property panel responsive with the old canvas frozen.
        view.press(0xE5)
        view.click(154, 261)
        wait("design=4 编辑    Button  Increment")
        expect_frame(button)
        view.click(344, 248)
        wait("design=3 编辑    TextBlock  Count")
        expect_frame(number)

        normal = win32gui.GetWindowRect(hwnd)
        work = win32api.GetMonitorInfo(win32api.MonitorFromWindow(hwnd, 2))["Work"]
        for maximized, expected in ((True, work), (False, normal)):
            width = win32gui.GetClientRect(hwnd)[2]
            x, y = win32gui.ClientToScreen(
                hwnd, (width - round(66 * scale), round(26 * scale))
            )
            point = (x & 65535) | ((y & 65535) << 16)
            hit = win32gui.SendMessage(hwnd, key.WM_NCHITTEST, 0, point)
            assert hit == key.HTMAXBUTTON
            for message in (key.WM_NCLBUTTONDOWN, key.WM_NCLBUTTONUP):
                win32gui.SendMessage(hwnd, message, hit, point)
            deadline = time.monotonic() + 4
            while (
                win32gui.GetWindowRect(hwnd) != expected and time.monotonic() < deadline
            ):
                time.sleep(0.05)
            assert bool(ctypes.windll.user32.IsZoomed(hwnd)) == maximized
            assert win32gui.GetWindowRect(hwnd) == expected
            time.sleep(0.3)
        expect_frame(number)
        view.close()
        assert process.wait(timeout=5) == 0
        assert (project / "Main.gui").read_bytes() == original
    with launch(
        output / "restore.log", [studio, "--workspace", workspace, "--verbose"], env=env
    ) as (process, wait):
        wait("file=Main.gui", "mode=canvas", "预览已显示")
        view = View(process, "Simple Studio - Project")
        view.close()
        assert process.wait(timeout=5) == 0


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    exe = Path(sys.argv[1]).resolve()
    for light in (False, True):
        with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
            exercise(exe, Path(tmp), light)
    # A terminal error in the command pump must be reported to Studio.
    with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
        root = Path(tmp)
        (root / "Main.gui").write_text("component Main { Panel Root {} }")
        # The newly published file can be visible before the rename handle closes.
        command = root / "command-1.json"
        command.write_text('{"op":"mode","running":true}')
        (root / "command-2.json").write_text("{}")
        held = win32file.CreateFile(
            str(command),
            key.DELETE,
            key.FILE_SHARE_READ | key.FILE_SHARE_WRITE | key.FILE_SHARE_DELETE,
            None,
            key.OPEN_EXISTING,
            key.FILE_ATTRIBUTE_NORMAL,
            None,
        )
        try:
            result = subprocess.run(
                [
                    exe.with_name("simple-studio-preview.exe"),
                    "--snapshot",
                    root,
                    "--project",
                    root,
                    "--entry",
                    "Main.gui",
                    "--editor",
                    "--software",
                    "--canvas",
                    "test",
                ],
                capture_output=True,
                check=False,
                timeout=8,
            )
        finally:
            held.Close()
        assert b"MODE run" in result.stdout and b"parse_error" not in result.stdout, (
            result.stdout
        )
        assert result.returncode == 1 and "ERROR 预览更新失败".encode() in result.stdout
    print(
        "Default designer, tab switching, selection, maximize, restore and shared command reads passed"
    )
