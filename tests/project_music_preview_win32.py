"""Exercise both simple-music page previews with the real Studio document session."""

import ctypes
import re
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
import win32ui
from PIL import Image, ImageChops
from project_navigation_win32 import View, launch


def capture(v):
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


def exercise(studio, root, host, output, page):
    log = output / (page + ".log")
    entry = root / (page + ".gui")
    saved = entry.read_bytes()
    args = [
        studio,
        "--project",
        root,
        "--entry",
        entry.name,
        "--preview-host",
        host,
        "--verbose",
    ]
    with launch(log, args) as (process, wait):
        wait("file=" + entry.name + " range=0-0")
        view = View(process, "Simple Studio - Project")

        def preview(alternate=False):
            view.press(key.VK_F10 if alternate else key.VK_F7)
            size = (
                "660 × 440 dp  en"
                if alternate
                else ("720" if page == "Settings" else "760") + " × 580 dp  zh-CN"
            )
            wait(f"预览已显示    {page}  {size}")
            pid = int(re.findall(rb"preview_pid=(\d+)", log.read_bytes())[-1])
            return View(SimpleNamespace(pid=pid), "Simple Studio - Preview / " + page)

        def shot(label):
            time.sleep(0.22)
            frame = capture(window)
            assert frame.getextrema()[1][1] - frame.getextrema()[1][0] > 100
            frame.save(output / (page + "-" + label + ".png"))
            return frame

        window = preview()
        original = shot("A")
        if page == "Settings":
            window.click(563, 265)
            popup = shot("popup")
            assert ImageChops.difference(original, popup).getbbox()
            window.click(150, 346)
            time.sleep(0.2)
            window.click(616, 265)
            applied = shot("apply")

            def region_changed(first, second, box):
                rect = tuple(round(v * window.scale) for v in box)
                return ImageChops.difference(
                    first.crop(rect), second.crop(rect)
                ).getbbox()

            assert region_changed(original, applied, (43, 220, 132, 244))
            window.click(635, 88)
            english = shot("language")
            for box in ((43, 288, 260, 323), (43, 442, 340, 464)):
                assert region_changed(applied, english, box), box
            window.click(550, 88)
            restored = shot("restored")
            assert not region_changed(applied, restored, (43, 442, 340, 464))

            window.click(632, 440)
            changed = shot("toggle")
            box = (600, 420, 670, 454)
        else:
            window.click(141, 152)
            preset = shot("preset")
            assert ImageChops.difference(original, preset).getbbox()

            def point(x):
                return round(x * window.scale) | (round(198 * window.scale) << 16)

            win32gui.PostMessage(window.window, key.WM_LBUTTONDOWN, 1, point(251))
            win32gui.PostMessage(window.window, key.WM_MOUSEMOVE, 1, point(125))
            drag = shot("drag")
            win32gui.PostMessage(window.window, key.WM_LBUTTONUP, 0, point(125))
            changed = shot("commit")
            box = (320, 180, 360, 215)
            rect = tuple(round(v * window.scale) for v in box)
            assert ImageChops.difference(preset.crop(rect), drag.crop(rect)).getbbox()
            assert not ImageChops.difference(
                drag.crop(rect), changed.crop(rect)
            ).getbbox()
        region = tuple(round(v * window.scale) for v in box)
        assert ImageChops.difference(
            original.crop(region), changed.crop(region)
        ).getbbox()
        # Delete a space in the first line, or reduce Processing's Gap from 12 to 2.
        view.click(418, 127)
        view.press(key.VK_HOME)
        if page == "Processing":
            for _ in range(3):
                view.press(key.VK_DOWN)
            view.press(key.VK_END)
            for _ in range(3):
                view.press(key.VK_LEFT)
        else:
            for _ in range(6):
                view.press(key.VK_RIGHT)
        view.press(key.VK_DELETE)
        wait("dirty=1")
        wait("源码有变化")
        old = window.window
        window = preview()
        assert not win32gui.IsWindow(old)
        restarted = shot("draft")
        if page == "Processing":
            assert ImageChops.difference(original, restarted).getbbox()
        window = preview(True)
        shot("B")
        window.close()
        wait("预览窗口已关闭")
        view.close()
        wait("有 1 份未保存的文档")
        view.click(1010, 35)
        wait("已取消关闭")
        view.click(535, 35)
        wait("dirty=0")
        assert entry.read_bytes() == saved
        view.close()
        assert process.wait(timeout=5) == 0
        print(page, "preview, input, draft restart, alternate and undo passed")


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, root, host, output = (Path(v).resolve() for v in sys.argv[1:])
    output.mkdir(parents=True, exist_ok=True)
    for page in ("Settings", "Processing"):
        exercise(studio, root, host, output, page)
