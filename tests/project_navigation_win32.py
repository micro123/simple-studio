"""Exercise the project workbench on an interactive Windows desktop."""

import ctypes
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path

import win32api
import win32con as key
import win32gui
import win32process


@contextmanager
def launch(log, args, *, env=None):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = key.SW_SHOWNOACTIVATE
    with log.open("wb") as output:
        process = subprocess.Popen(
            args, stdout=output, stderr=subprocess.STDOUT, startupinfo=startup, env=env
        )

    # Match each assertion only against new output from the process.
    offset = 0

    def wait_for(text, *also):
        nonlocal offset
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and process.poll() is None:
            data = log.read_bytes()
            # Inspector completion and the workbench frame can arrive in either order.
            ends = []
            for item in (text, *also):
                match = data.find(item.encode(), offset)
                if match < 0:
                    break
                ends.append(match + len(item.encode()))
            else:
                offset = max(ends)
                return
            time.sleep(0.04)
        raise AssertionError(
            f"Missing {(text, *also)!r}\n{log.read_text(encoding='utf-8', errors='replace')}"
        )

    try:
        yield process, wait_for
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)


def capture(v):
    import win32ui
    from PIL import Image

    hwnd = v.window
    _, _, w, h = win32gui.GetClientRect(hwnd)
    src = win32gui.GetDC(hwnd)
    dc = win32ui.CreateDCFromHandle(src)
    mem = dc.CreateCompatibleDC()
    bmp = win32ui.CreateBitmap()
    bmp.CreateCompatibleBitmap(dc, w, h)
    mem.SelectObject(bmp)
    try:
        assert ctypes.windll.user32.PrintWindow(hwnd, mem.GetSafeHdc(), 3)
        return Image.frombytes("RGB", (w, h), bmp.GetBitmapBits(True), "raw", "BGRX")
    finally:
        mem.DeleteDC()
        dc.DeleteDC()
        win32gui.ReleaseDC(hwnd, src)
        win32gui.DeleteObject(bmp.GetHandle())


class View:
    def __init__(self, process, title):
        windows = []

        def collect(hwnd, _):
            if (
                win32process.GetWindowThreadProcessId(hwnd)[1] == process.pid
                and win32gui.GetWindowText(hwnd) == title
            ):
                windows.append(hwnd)

        win32gui.EnumWindows(collect, None)
        (self.window,) = windows
        self.scale = ctypes.windll.user32.GetDpiForWindow(self.window) / 96

    def press(self, code):
        win32gui.PostMessage(self.window, key.WM_KEYDOWN, code, 1)
        win32gui.PostMessage(self.window, key.WM_KEYUP, code, 1)

    def space(self):
        self.press(key.VK_RIGHT)
        win32gui.PostMessage(self.window, key.WM_CHAR, ord(" "), 1)

    def click(self, x, y):
        point = round(x * self.scale) | (round(y * self.scale) << 16)
        win32gui.PostMessage(self.window, key.WM_MOUSEMOVE, 0, point)
        win32gui.PostMessage(self.window, key.WM_LBUTTONDOWN, 1, point)
        win32gui.PostMessage(self.window, key.WM_LBUTTONUP, 0, point)

    def command(self, name):
        # Logical button centers in the default 1080 x 740 dp project window.
        buttons = {
            "back": (649, 72),
            "definition": (734, 72),
            "undo": (836, 72),
            "redo": (905, 72),
            "save": (974, 72),
            "close": (1041, 72),
            "cancel": (895, 26),
            "discard": (792, 26),
            "preview": (705, 26),
            "stop_preview": (905, 26),
            "run_tests": (521, 26),
            "stop_run": (596, 26),
            # Inside the button with the preview status strip both shown and hidden.
            "apply": (931, 490),
        }
        self.click(*buttons[name])

    def close(self):
        win32gui.PostMessage(self.window, key.WM_CLOSE, 0, 0)


@contextmanager
def keyboard_modifier(view, vk):
    """Set a modifier only in the test and its own Studio window's shared input queue."""
    user = ctypes.windll.user32
    tid = win32api.GetCurrentThreadId()
    target = win32process.GetWindowThreadProcessId(view.window)[0]
    win32gui.PumpWaitingMessages()
    assert user.AttachThreadInput(tid, target, True)
    try:
        state = (ctypes.c_ubyte * 256)()
        assert user.GetKeyboardState(state)
        previous = state[vk]
        state[vk] = 128
        assert user.SetKeyboardState(state)
        try:
            yield
        finally:
            state[vk] = previous
            assert user.SetKeyboardState(state)
    finally:
        assert user.AttachThreadInput(tid, target, False)


@contextmanager
def foreground(view, point_in_client=(150, -12)):
    flags = key.SWP_NOMOVE | key.SWP_NOSIZE | key.SWP_NOACTIVATE
    previous = win32api.GetCursorPos()
    win32gui.SetWindowPos(view.window, key.HWND_TOPMOST, 0, 0, 0, 0, flags)
    try:
        # The project window can finish activating just after the editor opens.
        for _ in range(3):
            if win32gui.GetForegroundWindow() == view.window:
                break
            point = win32gui.ClientToScreen(view.window, point_in_client)
            assert win32gui.WindowFromPoint(point) == view.window
            win32api.SetCursorPos(point)
            time.sleep(0.08)
            win32api.mouse_event(key.MOUSEEVENTF_LEFTDOWN, 0, 0)
            win32api.mouse_event(key.MOUSEEVENTF_LEFTUP, 0, 0)
            time.sleep(0.3)
        assert win32gui.GetForegroundWindow() == view.window
        yield
    finally:
        win32api.SetCursorPos(previous)
        win32gui.SetWindowPos(view.window, key.HWND_NOTOPMOST, 0, 0, 0, 0, flags)


def ctrl(view, letter):
    if os.getenv("STUDIO_ISOLATED_DESKTOP"):
        with keyboard_modifier(view, key.VK_CONTROL):
            view.press(ord(letter))
            time.sleep(0.15)
        return
    with foreground(view):
        win32api.keybd_event(key.VK_CONTROL, 0, 0, 0)
        try:
            time.sleep(0.1)
            View.press(view, ord(letter))
            time.sleep(0.15)
        finally:
            win32api.keybd_event(key.VK_CONTROL, 0, key.KEYEVENTF_KEYUP, 0)


def exercise(exe, root, light):
    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
    if light:
        args.append("--light")
    with launch(root / "navigation.log", args) as (process, wait):
        wait("file=Main.gui range=0-0")
        view = View(process, "Simple Studio - Project")

        # Chrome keeps the title draggable and the preview command clickable.
        def hit(x, y):
            x, y = win32gui.ClientToScreen(
                view.window, (round(x * view.scale), round(y * view.scale))
            )
            return win32gui.SendMessage(
                view.window, key.WM_NCHITTEST, 0, (x & 65535) | ((y & 65535) << 16)
            )

        time.sleep(0.35)
        assert hit(265, 26) == key.HTCAPTION
        assert hit(724, 26) == key.HTCLIENT
        assert hit(1014, 26) == key.HTMAXBUTTON
        wait("panels=PO-")
        view.click(202, 106)  # Close the project tab, then restore its split.
        wait("panels=-O-")
        view.click(27, 88)
        wait("panels=PO-")
        view.click(27, 147)
        wait("panels=P--")
        view.click(27, 147)
        wait("panels=PO-")
        view.click(27, 207)
        wait("panels=POI")
        view.press(key.VK_F9)
        wait("panels=PO-")
        view.click(108, 138)
        entry, part = root / "Main.gui", root / "Parts.gui"
        source, definition = entry.read_bytes(), part.read_bytes()
        pos = source.rindex(b"Heading")
        site = f"file=Main.gui range={pos}-{pos + 7} history=0"
        destination = "file=Parts.gui range=10-17 history=1 dirty=0 tabs=2"
        view.press(key.VK_F6)
        view.press(key.VK_END)
        wait(site)
        view.press(key.VK_F12)
        wait(destination)
        view.command("back")
        wait(site)
        view.command("definition")
        wait(destination)

        # Failed refresh preserves the current tab and the previous location.
        entry.write_text("component Broken {", encoding="utf-8")
        view.press(key.VK_F5)
        wait("刷新失败，保留上次快照")
        view.command("back")
        wait(site)
        entry.write_bytes(source)
        part.unlink()
        view.press(key.VK_F5)
        wait("3 处待核对")
        view.press(key.VK_F8)
        wait("导入  Parts.gui")
        view.press(key.VK_F8)
        wait("引用  Heading    未找到静态定义")
        part.write_bytes(definition)
        view.press(key.VK_F5)
        wait("0 处待核对")
        view.click(110, 479)
        wait(site)
        view.press(key.VK_F12)
        wait(destination)
        view.space()
        wait("Parts.gui range=18-18 history=1 dirty=1 tabs=2")
        view.click(415, 106)
        wait(f"Main.gui range={pos}-{pos + 7} history=1 dirty=0 tabs=2")
        view.space()
        wait("Main.gui    未保存")
        view.press(key.VK_F5)
        wait("请先保存或关闭草稿")
        view.command("close")
        wait("Main.gui 有未保存的修改")
        view.command("cancel")
        wait("已取消关闭")
        view.close()
        wait("有 2 份未保存的文档")
        view.command("cancel")
        wait("已取消关闭")
        assert entry.read_bytes() == source and part.read_bytes() == definition
        for x, name in [(400, "Main.gui"), (625, "Parts.gui")]:
            if x == 625:
                view.click(x, 106)
                wait("Parts.gui range=18-18 history=1 dirty=1 tabs=2")
            view.command("undo")
            wait(name + "    与保存版本一致")
            view.command("redo")
            wait(name + "    未保存")
        view.command("save")
        wait("Parts.gui    已保存")
        saved = definition[:17] + b" " + definition[17:]
        assert part.read_bytes() == saved and entry.read_bytes() == source
        view.command("undo")
        wait("Parts.gui    未保存")
        external = b"// external\n" + saved
        part.write_bytes(external)
        view.command("save")
        wait("Parts.gui    检测到外部修改")
        view.command("close")
        wait("Parts.gui 有未保存的修改")
        view.command("discard")
        wait("dirty=1 tabs=1")
        view.command("save")
        wait("Main.gui    已保存")
        assert part.read_bytes() == external
        assert entry.read_bytes() == source[: pos + 7] + b" " + source[pos + 7 :]
        view.command("close")
        wait("从左侧打开文件")
        view.click(100, 166)
        wait("file=Parts.gui range=0-0 history=0 dirty=0 tabs=1")
        # Move the second reference below the viewport. Selecting it from
        # the outline must scroll the editor even while the list owns focus.
        entry.write_bytes(b"\n" * 60 + source)
        view.press(key.VK_F5)
        wait("file=Main.gui range=0-0")
        view.click(110, 479)
        long_site = f"Main.gui range={pos + 60}-{pos + 67} history=0"
        wait(long_site)
        view.press(key.VK_F12)
        new_pos = external.index(b"Heading")
        wait(f"Parts.gui range={new_pos}-{new_pos + 7} history=1 dirty=0 tabs=2")
        view.command("back")
        wait(long_site)
        log = (root / "navigation.log").read_text(encoding="utf-8")
        offsets = re.findall(long_site + r" .*?scroll=([\d.]+)", log)
        assert len(offsets) == 2 and offsets[0] == offsets[1] and float(offsets[0]) > 0
        view.close()
        assert process.wait(timeout=5) == 0


def runtime(exe, root):
    entry, part = root / "Main.gui", root / "Parts.gui"
    source = b'import "Parts.gui"; component Main { Part Card {} }'
    definition = b'component Part { Button Action { Width: 144; Text: "Apply"; } }'
    entry.write_bytes(source)
    part.write_bytes(definition)
    args = [
        exe,
        "--project",
        root,
        "--entry",
        "Main.gui",
        "--verbose",
        "-a",
        "studio.source.fixture",
    ]
    with launch(
        root / "fixture.log", [exe.with_name("studio-source-target.exe"), entry]
    ) as (target, ready):
        ready("ready")
        fixture = View(target, "Source fixture")
        with launch(root / "studio.log", args) as (process, wait):
            wait("当前窗口 4 个节点")
            project = View(process, "Simple Studio - Project")
            inspector = View(process, "Simple Studio - Inspector")
            inspector.press(key.VK_F6)
            wait("focus=tree")
            inspector.press(key.VK_END)
            wait("node=2 parent=1")
            inspector.press(key.VK_F4)
            wait("file=Main.gui range=37-41")
            inspector.click(68, 271)
            time.sleep(0.25)  # Let the expanded tree row reach layout.
            inspector.click(156, 307)
            wait("node=3 parent=2")
            inspector.click(930, 250)
            wait("file=Parts.gui range=17-23 history=0 dirty=0 tabs=2")
            wait("定义  Parts.gui:1:11")
            # Collapse the selection and delete the last digit of Width.
            end = definition.index(b"144") + 3
            for _ in range(1 + end - 23):
                project.press(key.VK_RIGHT)
            project.press(key.VK_BACK)
            wait(f"Parts.gui range={end - 1}-{end - 1} history=0 dirty=1")
            inspector.press(key.VK_F4)
            wait(
                "运行时  #3    Part    Parts.gui:1:18    Parts.gui 工作台与运行时版本不同"
            )
            assert entry.read_bytes() == source and part.read_bytes() == definition
            project.command("save")
            wait("Parts.gui    已保存")
            saved = definition.replace(b"144", b"14")
            assert part.read_bytes() == saved
            inspector.press(key.VK_F4)
            wait("入口或依赖已过期")
            fixture.press(key.VK_F5)
            ready("width=14\r\n" if sys.platform == "win32" else "width=14\n")
            inspector.press(key.VK_F5)
            wait("当前窗口 4 个节点")
            project.command("undo")
            wait("Parts.gui    未保存")
            project.close()
            wait("有 1 份未保存的文档")
            project.command("discard")
            assert process.wait(timeout=5) == 0
            assert part.read_bytes() == saved


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio = Path(sys.argv[1]).resolve()
    for light_theme in (False, True):
        with tempfile.TemporaryDirectory(dir=studio.parent) as temp:
            project = Path(temp)
            shutil.copytree(
                Path(__file__).resolve().parents[1] / "examples/project",
                project,
                dirs_exist_ok=True,
            )
            exercise(studio, project, light_theme)
    with tempfile.TemporaryDirectory(dir=studio.parent) as temp:
        runtime(studio, Path(temp))
    print("Project navigation, editing in both themes and runtime inspection passed")
