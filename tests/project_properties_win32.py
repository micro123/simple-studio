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


def check_row_alignment(view):
    # At the default window size the list starts at 126 dp and rows are 30 dp.
    # Measure visible ink independently for the heading, property, value and binding.
    frame = capture(view).convert("L")
    for label, left, right, center in [
        ("Dashboard", 856, 947, 141),
        ("Gap", 860, 903, 231),
        ("14", 1030, 1055, 231),
        ("资源", 888, 917, 291),
    ]:
        x, y, end, bottom = [
            round(v * view.scale) for v in (left, center - 14, right, center + 14)
        ]
        background = frame.getpixel((x, y))
        ink = (
            frame.crop((x, y, end, bottom))
            .point(lambda value: 255 if abs(value - background) > 45 else 0)
            .getbbox()
        )
        assert ink, label
        offset = (ink[1] + ink[3] - (bottom - y)) / (2 * view.scale)
        assert abs(offset) <= 2, (label, offset)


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

        def enter(text):
            view.press(key.VK_RETURN)
            time.sleep(0.15)
            for ch in text:
                win32gui.PostMessage(view.window, key.WM_CHAR, ord(ch), 1)
            time.sleep(0.15)
            view.command("apply")

        # The title image is loaded asynchronously after the first frame.
        # Verify both native icons before sending the first pointer event.
        deadline = time.monotonic() + 5
        while not win32gui.SendMessage(view.window, key.WM_GETICON, key.ICON_BIG, 0):
            assert time.monotonic() < deadline, "Studio window icon missing"
            time.sleep(0.04)
        assert win32gui.SendMessage(view.window, key.WM_GETICON, key.ICON_SMALL, 0)
        # Allow the initial window layout to settle before targeting the nested binding.
        time.sleep(0.2)
        view.click(619, 422)
        view.press(key.VK_F9)
        wait("panel=sample.name")
        view.press(key.VK_HOME)
        wait("panel=Dashboard 同类型控件")
        view.press(key.VK_DOWN)
        wait("panel=Panel.Flex")
        view.click(924, 231)
        wait("panel=Panel.Gap")
        check_row_alignment(view)
        enter("8")
        wait("dirty=1")
        view.command("undo")
        wait("dirty=0")
        view.click(924, 381)
        wait("panel=zh-CN    监听")
        wait("translations/sources/studio.monitor.json:")
        view.press(key.VK_END)
        wait("panel=TextBlock.Foreground")
        for _ in range(5):
            view.press(key.VK_UP)
        wait("panel=resources.accent 项目引用    2 处")
        view.click(927, 605)
        wait("file=Detail.gui")
        wait("history=1")
        wait("panel=resources.accent")
        view.command("back")
        wait("file=Main.gui")
        wait("history=0")
        wait("panel=resources.accent")
        view.press(key.VK_F6)
        view.press(key.VK_HOME)
        wait("panel=Dashboard 同类型控件")
        view.press(key.VK_DOWN)
        wait("panel=Panel.Flex")
        view.click(924, 291)
        wait("panel=resources.paper")
        enter("bad")
        wait("请输入一个 JSON 标量")
        assert profile.read_bytes() == data.encode()
        view.click(924, 291)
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

        view.click(940, 138)
        view.press(key.VK_END)
        view.press(key.VK_UP)
        view.press(key.VK_UP)
        wait("panel=sample.name")
        enter('"Studio B"')
        wait("已保存配置    model.name")
        saved = updated.replace(b"Studio A", b"Studio B")
        assert profile.read_bytes() == saved
        external = saved + b"\n"
        profile.write_bytes(external)
        view.click(932, 305)
        enter('"Studio C"')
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
