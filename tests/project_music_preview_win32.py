"""Exercise both simple-music page previews with the real Studio document session."""

import ctypes
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch


def exercise(studio, root, host, output, page, baseline=None):
    log = output / (page + ("-shared.log" if baseline is not None else ".log"))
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
        if baseline is not None:
            changed = shot("shared")
            # Only the shared group heading grows. The controls below stay put.
            y = 42 if page == "Settings" else 120
            title = tuple(round(v * window.scale) for v in (40, y - 13, 280, y + 16))
            widths = []
            for frame in (baseline, changed):
                ink = (
                    frame.crop(title)
                    .getchannel("G")
                    .point(lambda value: 255 if value > 128 else 0)
                )
                left, _, right, _ = ink.getbbox()
                widths.append(right - left)
            assert widths[1] > widths[0], (page, widths)
            controls = tuple(round(v * window.scale) for v in (40, y + 18, 280, y + 45))
            assert not ImageChops.difference(
                baseline.crop(controls), changed.crop(controls)
            ).getbbox()
            print(page, "group title widths (px)", widths)
            window.close()
            wait("预览窗口已关闭")
            view.close()
            assert process.wait(timeout=5) == 0
            return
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
        view.click(461, 138)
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
        wait("等待更新")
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
        view.command("cancel")
        wait("已取消关闭")
        view.command("undo")
        wait("dirty=0")
        assert entry.read_bytes() == saved
        view.close()
        assert process.wait(timeout=5) == 0
        print(page, "preview, input, draft restart, alternate and undo passed")
        return original


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, root, host, output = (Path(v).resolve() for v in sys.argv[1:])
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        copy = shutil.copytree(root, Path(tmp) / "native")
        baselines = {
            page: exercise(studio, copy, host, output, page)
            for page in ("Settings", "Processing")
        }
        parts = copy / "SettingsParts.gui"
        original = parts.read_bytes()
        token = b"FontSize: 13;"
        prefix = original[: original.index(token) + len(b"FontSize: 1")]
        with launch(
            output / "shared.log",
            [studio, "--project", copy, "--entry", parts.name, "--verbose"],
        ) as (process, wait):
            wait("file=" + parts.name)
            view = View(process, "Simple Studio - Project")
            time.sleep(0.4)
            view.click(461, 138)
            view.press(key.VK_HOME)
            for _ in range(prefix.count(b"\n")):
                view.press(key.VK_DOWN)
            view.press(key.VK_HOME)
            for _ in range(len(prefix.splitlines()[-1])):
                view.press(key.VK_RIGHT)
            view.press(key.VK_DELETE)
            win32gui.PostMessage(view.window, key.WM_CHAR, ord("9"), 1)
            wait("dirty=1")
            time.sleep(0.35)
            view.command("save")
            wait("已保存")
            view.close()
            assert process.wait(6) == 0
        assert parts.read_bytes() == original.replace(token, b"FontSize: 19;", 1)
        for page, baseline in baselines.items():
            exercise(studio, copy, host, output, page, baseline)
        assert (root / parts.name).read_bytes() == original
        print("Shared title edit verified in both music previews")
