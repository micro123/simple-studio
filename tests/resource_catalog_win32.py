"""Check the design resource catalog with real image and icon files."""

import ctypes
import json
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from PIL import Image
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(a).resolve() for a in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)


def exercise(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = Path(tmp)
        page = root / "Main.gui"
        original = """// resource("accent") stays here.
style Heading { Foreground: resource("accent"); }
component Main {
    Panel Root {
        TextBlock Title { Style: "Heading"; Text: resource("title"); }
        Border Mark { Background: resource(/* keep */ "accent"); Width: 90; Height: 28; }
        ImageView Art { Source: resource("tile"); Width: 80; Height: 40; }
    }
}
component SharedCaption { TextBlock { Text: "Reusable"; } }
"""
        page.write_text(original)
        alt = root / "Other.gui"
        alt.write_text(
            'component Other { TextBlock { Foreground: resource("accent"); } }'
        )
        config = root / "Main.preview.json"
        config.write_text(
            json.dumps(
                {
                    "theme": "theme.json",
                    "language": "en",
                    "languages": {"en": {"title": "Income"}},
                }
            )
        )
        palette = root / "theme.json"
        palette.write_text(
            json.dumps(
                {
                    "light": {"accent": "#2454a8", "family": "Segoe UI"},
                    "dark": {"accent": "#66beff", "family": "Segoe UI"},
                    "assets": {
                        "tile": "tile.png",
                        "badge": "badge.ico",
                        "absent": "gone.png",
                    },
                    "pages": ["Main.gui", "Other.gui"],
                },
                indent=2,
            )
        )
        Image.new("RGB", (60, 30), "#38c89f").save(root / "tile.png")
        Image.new("RGB", (60, 30), "#d85c32").save(root / "next.png")
        Image.new("RGB", (32, 32), "#8044bb").save(root / "badge.ico")
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")
        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")

            def shot(name):
                time.sleep(0.42)
                image = capture(v)
                image.save(out / f"{theme}-{name}.png")
                return image.convert("RGB")

            def search(query, confirm=True):
                time.sleep(0.36)
                v.click(1047, 427)
                wait("主题与资源")
                time.sleep(0.3)
                type_text(v, query)
                shot(query)
                wait(f"palette_bytes={len(query.encode())} selected=1")
                v.press(key.VK_RETURN if confirm else key.VK_ESCAPE)
                time.sleep(0.35)

            def save():
                time.sleep(0.35)
                v.command("save")
                wait("已保存")
                time.sleep(0.38)

            def goto(name):
                v.click(26, 386)
                wait("快速打开")
                time.sleep(0.3)
                type_text(v, name)
                time.sleep(0.35)
                v.press(key.VK_RETURN)
                time.sleep(0.45)

            time.sleep(0.4)
            v.click(315, 72)
            wait("mode=split")
            shot("start")
            for term in [
                "字体 family",
                "译文 Income",
                "共享组件 SharedCaption",
                "预览配置",
                "文件缺失 absent",
                "引用 accent",
            ]:
                search(term, False)
            for term, name, rgb in [
                ("图标 badge", "badge", (128, 68, 187)),
                ("图片 tile", "tile", (56, 200, 159)),
            ]:
                search(term)
                wait("编辑 assets." + name)
                im = shot(name + "-thumb")
                thumb = im.crop(
                    (int(im.width * 0.8), int(im.height * 0.7), im.width, im.height)
                )
                assert (
                    sum(c for c, color in thumb.getcolors(1000000) if color == rgb) > 60
                )
            ctrl(v, "A")
            type_text(v, '"next.png"')
            time.sleep(0.3)
            v.click(965, 687)
            wait("已保存共享资源")
            shot("replaced")
            assert json.loads(palette.read_bytes())["assets"]["tile"] == "next.png"
            search("重命名资源 accent")
            type_text(v, "family")
            v.press(key.VK_RETURN)
            wait("资源键已存在")
            shot("collision")
            assert page.read_text() == original and "family" in palette.read_text()
            alt.write_text("component")
            search("重命名资源 accent")
            type_text(v, "primary")
            v.press(key.VK_RETURN)
            wait("无法核对引用页")
            assert page.read_text() == original and "primary" not in palette.read_text()
            alt.write_text(
                'component Other { TextBlock { Foreground: resource("accent"); } }'
            )
            other_config = root / "Other.preview.json"
            other_config.write_text(
                json.dumps({"theme": "theme.json", "resources": {"primary": "local"}})
            )
            search("重命名资源 accent")
            type_text(v, "primary")
            v.press(key.VK_RETURN)
            wait("页面资源或译文存在同名键")
            assert page.read_text() == original and "primary" not in palette.read_text()
            other_config.write_text(json.dumps({"theme": "theme.json"}))
            alt.write_text('import "Missing.gui"; ' + alt.read_text())
            search("重命名资源 accent")
            type_text(v, "primary")
            v.press(key.VK_RETURN)
            wait("无法核对导入")
            assert page.read_text() == original and "primary" not in palette.read_text()
            part = root / "Part.gui"
            part.write_text(
                'component Part { Border { Background: resource("accent"); } }'
            )
            alt.write_text(alt.read_text().replace("Missing.gui", "Part.gui"))
            search("重命名资源 accent")
            type_text(v, "primary")
            v.press(key.VK_RETURN)
            time.sleep(0.7)
            shot("drafts")
            wait("file=theme.json")
            assert page.read_text() == original
            v.command("undo")
            time.sleep(0.4)
            v.command("redo")
            save()
            catalog = json.loads(palette.read_bytes())
            assert all(
                "primary" in catalog[g] and "accent" not in catalog[g]
                for g in ("light", "dark")
            )
            goto("Part.gui")
            save()
            assert 'resource("primary")' in part.read_text()
            goto("Other.gui")
            save()
            assert 'resource("primary")' in alt.read_text()
            goto("Main.gui")
            save()
            assert page.read_text() == original.replace(
                '"accent"', '"primary"'
            ).replace('// resource("primary")', '// resource("accent")')
            v.click(315, 72)
            wait("mode=split")
            shot("updated")
            search("预览配置")
            wait("file=Main.preview.json")
            shot("profile")
            v.close()
            assert p.wait(6) == 0
        with launch(out / f"{theme}-reopen.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.4)
            v.click(315, 72)
            wait("mode=split")
            time.sleep(0.45)
            v.click(115, 177)
            wait("TextBlock  Title")
            im = shot("reopen")
            assert (
                sum(c for c, color in im.getcolors(3000000) if color == (216, 92, 50))
                > 500
            )
            v.close()
            assert p.wait(6) == 0


for theme in ("dark", "light"):
    exercise(theme)
print("Both themes passed catalog search, thumbnail, replace, rename and reopen")
