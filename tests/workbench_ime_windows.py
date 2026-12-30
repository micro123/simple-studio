"""Exercise actual installed Windows Chinese IME on the foreground Studio test window.

Run on an interactive desktop. This deliberately uses OS keyboard injection and
the installed input method, not synthetic NativeGui composition events.
"""

import argparse
import ctypes
import os
import shutil
import subprocess
import time
from pathlib import Path

import win32api
import win32gui
import win32process
from edit_run_automation import capture, connect


def exercise(build, output, light):
    output.mkdir(parents=True)
    project = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter", output / "project"
    )
    original = (project / "Main.gui").read_bytes()
    command = [
        build / "simple-studio.exe",
        "--project",
        project,
        "--entry",
        "Main.gui",
        "--automation",
        f"studio-ime-{os.getpid()}",
    ]
    if light:
        command.append("--light")
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    with (output / "studio.log").open("wb") as log:
        process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    client = None
    foreground = win32gui.GetForegroundWindow()

    def press(key):
        win32api.keybd_event(key, 0, 0, 0)
        win32api.keybd_event(key, 0, 2, 0)
        time.sleep(0.1)

    try:
        client = connect(
            f"studio-ime-{os.getpid()}",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (window,) = client.windows()
        window.find_one(automation_id="CodeView").invoke()
        editor = window.locator(automation_id="source:Main.gui").wait("visible")
        editor.focus()
        window.until(lambda _: editor.describe()["text_input_ready"])
        windows = []
        win32gui.EnumWindows(
            lambda hwnd, _: (
                windows.append(hwnd)
                if win32process.GetWindowThreadProcessId(hwnd)[1] == process.pid
                and win32gui.GetWindowText(hwnd) == "Simple Studio - Project"
                else None
            ),
            None,
        )
        (hwnd,) = windows
        thread = win32process.GetWindowThreadProcessId(hwnd)[0]
        user32 = ctypes.windll.user32
        user32.GetKeyboardLayout.restype = ctypes.c_void_p
        layout = user32.GetKeyboardLayout(thread)
        if layout & 0xFFFF != 0x0804:
            print(
                "SKIP: the Studio thread does not have the installed Chinese IME selected",
                flush=True,
            )
            return 77
        user32.AttachThreadInput(win32api.GetCurrentThreadId(), thread, True)
        try:
            win32gui.SetForegroundWindow(hwnd)
            win32gui.SetFocus(hwnd)
        finally:
            user32.AttachThreadInput(win32api.GetCurrentThreadId(), thread, False)
        assert win32gui.GetForegroundWindow() == hwnd
        before = editor.describe()["value"]
        identity = editor.describe()["node"]
        window.trace_start()
        press(0x4E)
        press(0x49)
        window.until(
            lambda _: any(
                record["kind"] == 8 for record in window.trace_read()["records"]
            )
        )
        assert editor.describe()["value"] == before
        capture(window, output, "actual-ime-preedit")
        for action_id in ("CanvasView", "CloseTab"):
            try:
                window.find_one(automation_id=action_id).invoke()
            except RuntimeError as error:
                assert "error_kind=15" in str(error), error
            else:
                raise AssertionError(
                    "A composition-protected automation action was accepted"
                )
        assert editor.describe()["visible"] and editor.describe()["node"] == identity
        win32api.keybd_event(0x11, 0, 0, 0)
        press(0x57)
        win32api.keybd_event(0x11, 0, 2, 0)
        window.layout_stable()
        assert (
            editor.describe()["node"] == identity
            and editor.describe()["value"] == before
        )
        assert (project / "Main.gui").read_bytes() == original
        capture(window, output, "preedit-transfer-close-refused")
        press(0x1B)
        window.layout_stable()
        assert editor.describe()["value"] == before
        editor.focus()
        press(0x4E)
        press(0x49)
        press(0x20)
        window.until(lambda _: editor.describe()["value"] != before)
        committed = editor.describe()["value"]
        assert any(ord(character) > 127 for character in committed[:8])
        capture(window, output, "actual-ime-committed")
        window.find_one(automation_id="Undo").invoke()
        window.until(lambda _: editor.describe()["value"] == before)
        window.find_one(automation_id="Redo").invoke()
        window.until(lambda _: editor.describe()["value"] == committed)
        window.find_one(automation_id="Undo").invoke()
        window.until(lambda _: editor.describe()["value"] == before)
        assert (project / "Main.gui").read_bytes() == original
        window.manage("window_close")
        client.close()
        client = None
        assert process.wait(15) == 0
        print(
            f"{'light' if light else 'dark'} actual Windows IME preedit, transfer/close refusal, cancellation, Chinese commit and one-step history passed",
            flush=True,
        )
        return 0
    except Exception:
        if client:
            capture(window, output, "failure")
        raise
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(10)
        if foreground and win32gui.IsWindow(foreground):
            try:
                win32gui.SetForegroundWindow(foreground)
            except win32gui.error as error:
                print(
                    "Previous foreground could not be restored:",
                    error.winerror,
                    flush=True,
                )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run = args.output.resolve() / f"run-{time.time_ns()}"
    for light in (False, True):
        result = exercise(
            args.build.resolve(), run / ("light" if light else "dark"), light
        )
        if result:
            return result
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
