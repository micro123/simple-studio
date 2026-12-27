"""Exercise the property panel and both independent previews on the Windows desktop."""

import ctypes
import json
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_preview_win32 import preview_window


def check_row_alignment(view, cells, *, max_spread_px=None):
    frame = capture(view).convert("L")
    centers = []
    for label, left, right, center in cells:
        x, y, end, bottom = [
            round(v * view.scale) for v in (left, center - 9, right, center + 9)
        ]
        background = frame.getpixel((x, y))
        ink = (
            frame.crop((x, y, end, bottom))
            .point(lambda value, bg=background: 255 if abs(value - bg) > 45 else 0)
            .getbbox()
        )
        assert ink, label
        offset = (ink[1] + ink[3] - (bottom - y)) / (2 * view.scale)
        assert abs(offset) <= 2, (label, offset)
        centers.append(y + (ink[1] + ink[3]) / 2)
    if max_spread_px is not None:
        assert max(centers) - min(centers) <= max_spread_px, (cells, centers)


def check_paper(log):
    window, pid = preview_window(log)
    win32gui.SetWindowPos(
        window, key.HWND_TOPMOST, 100, 100, 0, 0, key.SWP_NOSIZE | key.SWP_NOACTIVATE
    )
    time.sleep(0.25)
    dc = win32gui.GetDC(window)
    try:
        # COLORREF is 0x00BBGGRR. Sample the empty inset outside the content.
        pixel = ctypes.windll.gdi32.GetPixel(dc, 16, 16)
        assert pixel == 0xFFEFE4, hex(pixel)
    finally:
        win32gui.ReleaseDC(window, dc)
    return pid


def exercise(exe, root, light):
    profile = root / "Main.preview.json"
    source = root / "Main.gui"
    original = source.read_bytes()
    config = json.loads(profile.read_bytes())
    config["catalog"] = "output/catalogs/studio.monitor/zh-CN.json"
    data = json.dumps(config, ensure_ascii=False, indent=2).replace(
        "#f5fafb", r"\u0023f5fafb"
    )
    profile.write_bytes(data.encode())
    log = root / "panel.log"
    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
    if light:
        args.append("--light")
    with launch(log, args) as (process, wait):
        wait("file=Main.gui")
        view = View(process, "Simple Studio - Project")

        def replace(x, y, text):
            view.click(x, y)
            view.press(key.VK_END)
            for _ in range(18):
                view.press(key.VK_BACK)
            for ch in text:
                win32gui.PostMessage(view.window, key.WM_CHAR, ord(ch), 1)
            time.sleep(0.18)

        def enter(text, y=659):
            replace(860, y, text)
            view.click(1040, y)

        # The title image is loaded asynchronously after the first frame.
        # Verify both native icons before sending the first pointer event.
        deadline = time.monotonic() + 5
        while not win32gui.SendMessage(view.window, key.WM_GETICON, key.ICON_BIG, 0):
            assert time.monotonic() < deadline, "Studio window icon missing"
            time.sleep(0.04)
        assert win32gui.SendMessage(view.window, key.WM_GETICON, key.ICON_SMALL, 0)
        # Allow the initial window layout to settle before targeting the nested binding.
        time.sleep(0.2)

        view.press(key.VK_F9)
        wait("panel=Panel.Flex")
        time.sleep(0.25)
        view.click(758, 335)
        wait("panel=Panel.Padding")
        time.sleep(0.25)
        capture(view).save(exe.parent / f"property-insets-{light}.png")
        check_row_alignment(
            view,
            [
                ("Gap", 762, 806, 309),
                ("14", 886, 961, 309),
                ("Left", 766, 782, 362),
                ("Top", 844, 860, 362),
                ("Right", 922, 938, 362),
                ("Bottom", 1000, 1016, 362),
            ],
        )
        replace(920, 309, "8")
        view.click(784, 339)
        wait("panel=Panel.Gap")
        wait("dirty=1")
        view.command("undo")
        wait("dirty=0")
        view.click(521, 321)
        wait("panel=zh-CN    监听")
        wait("translations/sources/studio.monitor.json:")
        view.click(618, 361)
        wait("panel=resources.accent ▸  项目引用    2 处")
        view.click(850, 690)
        time.sleep(0.2)
        view.click(930, 635)
        wait("file=Detail.gui")
        wait("history=1")
        wait("panel=resources.accent")
        view.command("back")
        wait("file=Main.gui")
        wait("history=0")
        wait("panel=resources.accent")
        view.click(853, 575)
        time.sleep(0.15)
        view.click(585, 282)
        wait("panel=resources.paper")
        enter("bad")
        wait("请输入一个 JSON 标量")
        assert profile.read_bytes() == data.encode()
        enter('"#e4efff"')
        wait("已保存配置    paper")
        updated = data.replace(r"\u0023f5fafb", "#e4efff").encode()
        assert profile.read_bytes() == updated

        view.press(key.VK_F7)
        wait("预览已显示    Main  520 × 300 dp  zh-CN")
        pid = check_paper(log)
        view.press(key.VK_F10)
        wait("预览已显示    Main  360 × 288 dp  en")
        assert check_paper(log) != pid
        view.command("stop_preview")
        wait("预览已停止")

        time.sleep(0.25)
        view.click(516, 422)
        wait("panel=sample.name")
        enter('"Studio B"', 634)
        wait("已保存配置    model.name")
        saved = updated.replace(b"Studio A", b"Studio B")
        assert profile.read_bytes() == saved
        external = saved + b"\n"
        profile.write_bytes(external)
        enter('"Studio C"', 634)
        wait("配置已被外部修改，未覆盖")
        assert profile.read_bytes() == external and source.read_bytes() == original
        view.close()
        assert process.wait(timeout=5) == 0


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio = Path(sys.argv[1]).resolve()
    example = Path(__file__).resolve().parents[1] / "examples/properties"
    with tempfile.TemporaryDirectory(dir=studio.parent, prefix="属性 项目 ") as temp:
        project = Path(temp)
        shutil.copytree(example, project, dirs_exist_ok=True)
        subprocess.run(
            [
                sys.argv[2],
                "compile",
                "--strict",
                "--project",
                project / "translations/i18n.project.json",
                "--out",
                project / "output",
            ],
            check=True,
            timeout=15,
        )
        for light in (False, True):
            shutil.copyfile(
                example / "Main.preview.json", project / "Main.preview.json"
            )
            exercise(studio, project, light)
    print(
        "Property edits, references, translation lookup, profile conflicts and both preview colors passed"
    )
