"""Exercise shared PropertyGrid selection, reversible writes and style navigation."""

import ctypes
import os
import sys
import tempfile
import time
from pathlib import Path

import win32api
import win32con as key
import win32gui
from project_navigation_win32 import View, keyboard_modifier, launch


def type_text(view, text):
    for char in text:
        win32gui.PostMessage(view.window, key.WM_CHAR, ord(char), 1)


def exercise(studio, root, light):
    doc = root / "Main.gui"
    original = (
        Path(__file__).resolve().parents[1] / "examples/selection/Main.gui"
    ).read_bytes()
    doc.write_bytes(original)
    args = [studio, "--project", root, "--entry", "Main.gui", "--verbose"]
    if light:
        args.append("--light")
    with launch(root / "selection.log", args) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        if os.getenv("STUDIO_ISOLATED_DESKTOP"):
            time.sleep(0.3)
            v.click(27, 330)
        else:
            win32gui.SetWindowPos(
                v.window, key.HWND_TOPMOST, 0, 0, 0, 0, key.SWP_NOMOVE | key.SWP_NOSIZE
            )
            time.sleep(0.3)
            # Activate the window with the same mouse click that selects Design.
            point = win32gui.ClientToScreen(
                v.window, (round(27 * v.scale), round(330 * v.scale))
            )
            assert win32gui.WindowFromPoint(point) == v.window, (
                "Design button is obscured"
            )
            previous = win32api.GetCursorPos()
            try:
                win32api.SetCursorPos(point)
                win32api.mouse_event(key.MOUSEEVENTF_LEFTDOWN, 0, 0)
                win32api.mouse_event(key.MOUSEEVENTF_LEFTUP, 0, 0)
            finally:
                win32api.SetCursorPos(previous)
        wait("design=1")
        time.sleep(0.3)
        v.click(110, 178)
        wait("design=2")
        time.sleep(0.3)
        if not light:
            with keyboard_modifier(v, key.VK_CONTROL):
                v.click(390, 218)
                wait("multi=2")
            time.sleep(0.3)
        v.click(958, 458)
        type_text(v, "FontSize" if light else "Width")
        time.sleep(0.4)
        v.press(key.VK_F6)
        time.sleep(0.25)
        if light:
            v.click(841, 663)
            wait("2 处 · 主题 → 继承 → 命名样式 16")
            time.sleep(0.35)
            v.click(776, 663)
            start = original.index(b"FontSize")
            wait(f"range={start}-{start + 8}")
        else:
            wait("Width   ·   混合值")
            type_text(v, "146")
            time.sleep(0.3)
            v.click(953, 663)
            wait("已应用 Width · 2 个控件")
            wait("146 × 40 dp")
            time.sleep(0.25)
            v.command("save")
            wait("已保存")
            assert doc.read_bytes().count(b"Width: 146;") == 2
        time.sleep(0.3)
        v.command("undo")
        time.sleep(0.35)
        if not light:
            v.command("save")
            wait("已保存")
        else:
            wait("dirty=0")
        assert doc.read_bytes() == original
        v.close()
        assert process.wait(6) == 0


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
        for light in (False, True):
            exercise(exe, Path(tmp), light)
    print("Shared grid multi-edit, undo, inherited value and source navigation passed")
