import ctypes
import json
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from PIL import Image
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    page = Path(tmp) / "Main.gui"
    root = Path(tmp)
    Image.new("RGB", (42, 20), "#29bc90").save(root / "tile.png")
    (root / "theme.json").write_text(
        json.dumps(dict(light={}, dark={}, assets={"tile": "tile.png"}))
    )
    (root / "Main.preview.json").write_text(json.dumps(dict(theme="theme.json")))
    page.write_text("""component Main {
    Panel Settings {
        Padding: 16;
        Gap: 10;
        Button Apply { Text: "Apply"; Width: 160; Height: 40; FontSize: 20; }
        Icon Mark { Width: 160; Height: 40; Glyph: "+"; FontSize: 24; }
        ImageView Photo { Width: 160; Height: 40; }
    }
}
""")
    original = page.read_bytes()
    with launch(
        exe.parent / "typography.log",
        [exe, "--project", tmp, "--entry", "Main.gui", "--verbose"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")

        def choose(text):
            time.sleep(0.32)
            for c in text:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            time.sleep(0.32)
            v.press(key.VK_RETURN)

        def action(text):
            time.sleep(0.42)
            v.click(26, 429)
            wait("命令面板")
            choose("选区属性")
            time.sleep(0.55)
            capture(v).save(exe.parent / "recent-options.png")
            choose(text)

        time.sleep(0.35)
        v.click(315, 72)
        wait("mode=split")
        time.sleep(0.45)
        v.click(383, 168)
        wait("160 × 40 dp")
        action("字体 标题")
        wait("dirty=1")
        time.sleep(0.6)
        v.command("save")
        wait("已保存")
        assert (
            b"FontSize: 24" in page.read_bytes()
            and b"FontWeight: 600" in page.read_bytes()
        )
        action("历史 FontSize 20")
        wait("dirty=1")
        time.sleep(0.55)
        v.command("save")
        wait("已保存")
        assert b"FontSize: 20" in page.read_bytes()
        capture(v).save(exe.parent / "font-result.png")
        for y, target, query, expected in [
            (178, "Button  Apply", "字体族 Consolas", 'FontFamily: "Consolas"'),
            (204, "Icon  Mark", "图标 ★", 'Glyph: "★"'),
            (
                231,
                "ImageView  Photo",
                "图片缩放 UniformToFill",
                'Stretch: "UniformToFill"',
            ),
            (231, "ImageView  Photo", "图片 tile", 'Source: resource("tile")'),
        ]:
            v.click(126, y)
            time.sleep(0.35)
            action(query)
            wait("dirty=1")
            time.sleep(0.55)
            v.command("save")
            wait("已保存")
            assert expected in page.read_text(encoding="utf8"), (
                target,
                page.read_bytes(),
            )
            shot = capture(v)
            shot.save(exe.parent / f"font-{expected.split(':')[0]}.png")
        # Both ends must be painted even though the fixture is narrower than the frame.
        for x in (360, 480):
            red, green, blue = shot.getpixel((round(x * v.scale), round(270 * v.scale)))
            assert red < 60 and green > 165 and 130 < blue < 175
        for _ in range(6):
            v.command("undo")
            time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert page.read_bytes() == original
        v.close()
        assert p.wait(6) == 0
