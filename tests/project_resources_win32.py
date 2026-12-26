"""Compile real catalogs, follow a translated label and compare the two preview languages."""

import ctypes
import json
import os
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
from project_preview_win32 import preview_window

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio = Path(sys.argv[1]).resolve()
if sys.argv[2] == "-":
    os.environ.pop("STUDIO_I18N", None)
else:
    os.environ["STUDIO_I18N"] = str(Path(sys.argv[2]).resolve())
with tempfile.TemporaryDirectory(dir=studio.parent) as temp:
    root = Path(temp)
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/properties",
        root,
        dirs_exist_ok=True,
        ignore=shutil.ignore_patterns("build-*"),
    )
    po = root / "translations/po/studio.monitor/zh-CN.po"
    original = po.read_bytes()
    compiled = root / "build-studio-i18n/Main.catalog.json"
    log = root / "translations.log"
    with launch(
        log, [studio, "--project", root, "--entry", "Main.gui", "--verbose", "--light"]
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        time.sleep(0.25)

        def compile_catalog(success=True):
            v.click(205, 72)
            time.sleep(0.12)
            v.press(key.VK_END)
            v.press(key.VK_RETURN)
            wait("翻译已编译" if success else "构建失败    翻译")

        def preview(alternate=False):
            v.press(key.VK_F10 if alternate else key.VK_F7)
            wait(
                "预览已显示    Main  "
                + ("360 × 288 dp  en" if alternate else "520 × 300 dp  zh-CN")
            )
            window, pid = preview_window(log)
            time.sleep(0.3)
            image = capture(SimpleNamespace(window=window))
            if len(sys.argv) > 3:
                image.save(Path(sys.argv[3]) / ("en.png" if alternate else "zh.png"))
            v.command("stop_preview")
            wait("预览已停止")
            return image

        def locate(text):
            v.click(145, 72)
            time.sleep(0.15)
            v.click(196, 352)  # View > 资源与译文
            wait("资源与译文    5 项")
            # The native input session starts after the popup frame is presented.
            time.sleep(0.15)
            for c in text:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            wait(f"palette_bytes={len(text.encode())} selected=1")
            v.press(key.VK_RETURN)

        compile_catalog()
        previous = compiled.read_bytes()
        a, b = preview(), preview(True)
        po.write_bytes(original.replace("电平 {0}".encode(), "电平".encode()))
        compile_catalog(False)
        assert compiled.read_bytes() == previous
        po.write_bytes(original.replace("监听".encode(), "实时监听".encode()))
        compile_catalog()
        assert compiled.read_bytes() != previous
        locate("实时监听")
        wait("panel=zh-CN    实时监听")
        wait("translations/sources/studio.monitor.json:")
        updated, english = preview(), preview(True)
        assert ImageChops.difference(a, updated).getbbox()
        assert not ImageChops.difference(b, english).getbbox()
        config = root / "Main.preview.json"
        data = json.loads(config.read_bytes())
        del data["resources"]["accent"]
        config.write_text(json.dumps(data), encoding="utf8")
        locate("accent")
        wait("未配置 resources.accent")
        v.close()
        assert p.wait(6) == 0
print(
    "Translated label and missing resource located, stale overwrite rejected and both languages rendered"
)
