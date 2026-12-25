"""Check theme references and interactive preview against a disposable ledger."""

import ctypes
from pathlib import Path
import shutil
import sys
import tempfile
import time
import win32con as key
import win32gui
import win32api
from project_navigation_win32 import View, launch, capture
from project_preview_win32 import preview_window

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()


def shot(v, name):
    time.sleep(0.45)
    image = capture(v)
    image.resize((image.width // 2, image.height // 2)).save(
        exe.parent / f"m20-{name}.png"
    )
    return image


with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    root = Path(tmp)
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/ledger",
        root,
        dirs_exist_ok=True,
    )
    page = root / "Main.gui"
    source = page.read_bytes().replace(
        b"Button Filter {",
        b'Button Filter { Background: resource("accent"); Foreground: "#ffffff";',
    )
    source = b'style Over { Background: "#91cdee"; }\n' + source.replace(
        b'Button { Text: resource("query")',
        b'Button { Hover: "Over"; Text: resource("query")',
    )
    page.write_bytes(source)
    log = root / "studio.log"
    with launch(
        log, [exe, "--project", root, "--entry", "Main.gui", "--verbose", "--light"]
    ) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.6)
        v.click(102, 202)
        time.sleep(0.4)

        def theme(query):
            v.click(1047, 427)
            wait("主题与资源")
            time.sleep(0.35)
            for ch in query:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)
            time.sleep(0.35)

        theme("accent")
        shot(v, "menu")
        v.press(key.VK_DOWN)
        v.press(key.VK_DOWN)
        v.press(key.VK_RETURN)
        shot(v, "edit")
        wait("编辑 light.accent")
        for _ in range(7):
            v.press(key.VK_BACK)
        time.sleep(0.3)
        for ch in "#872058":
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(ch), 1)
        time.sleep(0.4)
        v.click(961, 689)
        shot(v, "saved")
        wait("已保存共享资源")
        theme("交互")
        v.press(key.VK_RETURN)
        wait("预览已显示")
        hwnd, pid = preview_window(log)
        from types import SimpleNamespace

        preview = SimpleNamespace(window=hwnd)
        shot(preview, "preview")
        from PIL import ImageChops

        scale = ctypes.windll.user32.GetDpiForWindow(hwnd) / 96
        normal = capture(preview)
        for x in (95, 270):
            assert normal.getpixel((round(x * scale), round(78 * scale))) == (
                135,
                32,
                88,
            )
        point = round(65 * scale) | (round(414 * scale) << 16)
        old = win32api.GetCursorPos()
        try:
            win32api.SetCursorPos(
                win32gui.ClientToScreen(hwnd, (round(65 * scale), round(414 * scale)))
            )
            hover = shot(preview, "hover")
        finally:
            win32api.SetCursorPos(old)
        win32gui.PostMessage(hwnd, key.WM_LBUTTONDOWN, 1, point)
        down = shot(preview, "down")
        win32gui.PostMessage(hwnd, key.WM_LBUTTONUP, 0, point)
        win32gui.PostMessage(hwnd, key.WM_KEYDOWN, key.VK_TAB, 1)
        win32gui.PostMessage(hwnd, key.WM_KEYUP, key.VK_TAB, 1)
        focus = shot(preview, "focus")
        assert ImageChops.difference(normal, hover).getbbox()
        assert ImageChops.difference(hover, down).getbbox()
        assert ImageChops.difference(normal, focus).getbbox()
        v.command("stop_preview")
        time.sleep(0.65)
        theme("切换到深色")
        v.press(key.VK_RETURN)
        shot(v, "dark")
        theme("交互")
        v.press(key.VK_RETURN)
        wait("预览已显示")
        wait("深色")
        preview.window, _ = preview_window(log)
        night = shot(preview, "night")
        assert night.getpixel((round(270 * scale), round(78 * scale))) == (50, 100, 186)
        v.command("stop_preview")
        time.sleep(0.65)
        theme("accent")
        v.press(key.VK_DOWN)
        v.press(key.VK_RETURN)
        shot(v, "jump")
        token = b'resource("accent")'
        start = source.rindex(token)
        wait(f"range={start}-{start + len(token)}")
        wait("accent · 深色 · zh-CN")
        assert page.read_bytes() == source
        v.close()
        assert process.wait(6) == 0
