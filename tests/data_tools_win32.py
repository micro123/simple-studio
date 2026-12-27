"""Generate a bound ledger by dragging model tools onto a real designer canvas."""

import ctypes
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, ctrl, launch
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe, out = [Path(x).resolve() for x in sys.argv[1:]]
out.mkdir(parents=True, exist_ok=True)
host = exe.parent / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"


def run(theme):
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root = shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/ledger",
            Path(tmp) / "ledger",
        )
        page = root / "Main.gui"
        original = """// Data tools must preserve this line.
component Main {
    Panel Root { Height: 482; Gap: 8; Padding: 10;
        Row { Height: 36; Gap: 6;
            Button { Flex: 1; Text: resource("add"); IsEnabled: script.canEdit; on Click { script.add() } }
            Button { Flex: 1; Text: resource("remove"); IsEnabled: script.canEdit; on Click { script.remove(script.selected) } }
            Button { Flex: 1; Text: script.filter; on Click { script.filter_expenses() } }
        }
        TextBlock Total { Text: script.summary; Height: 28; }
    }
}
"""
        page.write_text(original)
        args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
        if theme == "light":
            args.append("--light")

        def shot(name):
            time.sleep(0.42)
            capture(v).save(out / f"{theme}-{name}.png")

        def data(query):
            time.sleep(0.35)
            v.click(26, 601)
            wait("设计数据")
            time.sleep(0.35)
            type_text(v, query)
            wait(f"palette_bytes={len(query.encode())} selected=1")
            shot(query)
            v.press(key.VK_RETURN)
            time.sleep(0.4)

        def drag(label):
            data("拖放 " + label)
            wait("已选工具")
            shot("before-" + label)
            for msg, x, y in [
                (key.WM_LBUTTONDOWN, 182, 652),
                (key.WM_MOUSEMOVE, 355, 390),
                (key.WM_MOUSEMOVE, 463, 549),
                (key.WM_LBUTTONUP, 463, 549),
            ]:
                win32gui.PostMessage(
                    v.window,
                    msg,
                    int(msg != key.WM_LBUTTONUP),
                    round(x * v.scale) | (round(y * v.scale) << 16),
                )
                time.sleep(0.22)
                if y == 549 and msg == key.WM_MOUSEMOVE:
                    shot("place-" + label)
            shot(label)
            wait("dirty=1")
            v.command("save")
            wait("已保存")
            time.sleep(0.35)
            return page.read_text()

        with launch(out / f"{theme}.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.5)
            v.click(274, 72)
            wait("mode=canvas")
            shot("start")
            assert "script.save(arg0)" in drag("可编辑表单")
            assert "script.edit(row.key)" in drag("列表 收支记录")
            saved = drag("图表 收支对比")
            assert 'LegendPlacement: "OutsideRight"' in saved
            assert "ScrollOnOverflow: true" in saved
            assert "Series: script.series" in saved
            assert saved.startswith("// Data tools")
            assert "挂载失败" not in (out / f"{theme}.log").read_text(encoding="utf8")
            for label in (
                "只读权限",
                "空列表",
                "滚动列表",
                "超长文本",
                "切换语言 en",
                "恢复项目样本",
            ):
                data(label)
                shot("view-" + label)
            for _ in range(3):
                v.command("undo")
                time.sleep(0.36)
            v.command("save")
            wait("已保存")
            time.sleep(0.4)
            assert page.read_text() == original
            for _ in range(3):
                v.command("redo")
                time.sleep(0.36)
            v.command("save")
            wait("已保存")
            time.sleep(0.4)
            assert page.read_text() == saved
            v.close()
            assert p.wait(6) == 0
        with launch(out / f"{theme}-reopen.log", args) as (p, wait):
            wait("file=Main.gui")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.4)
            v.click(274, 72)
            wait("mode=canvas")
            shot("reopened")
            v.close()
            assert p.wait(6) == 0
        env = dict(
            os.environ,
            PATH=str(exe.parent) + os.pathsep + os.environ["PATH"],
            PYTHONHOME=os.environ["STUDIO_PYTHON_HOME"],
            XDG_DATA_HOME=tmp,
        )
        for language in ("python", "lua"):
            if language == "lua":
                shutil.copy(Path(__file__).parent / "fixtures/bound_ledger.lua", root)
                assets = root / "assets.json"
                mapping = json.loads(assets.read_bytes())
                mapping["files"].append(
                    {"source": "bound_ledger.lua", "path": "bound_ledger.lua"}
                )
                assets.write_text(json.dumps(mapping))
                manifest = root / "app.json"
                app = json.loads(manifest.read_bytes())
                app["script"]["entry"] = "bound_ledger.lua"
                manifest.write_text(json.dumps(app))
            with launch(
                out / f"{theme}-{language}-host.log",
                [
                    host,
                    root,
                    "--renderer",
                    "software",
                    "--diagnostics",
                    "--observe",
                    "summary,selected,amount",
                ],
                env=env,
            ) as (p, wait):
                wait('"kind":"frame"')
                v = View(p, "Studio Ledger")
                shot(language + "-host")
                v.click(136, 156)
                time.sleep(0.4)
                v.click(190, 108)
                time.sleep(0.2)
                ctrl(v, "A")
                type_text(v, "100")
                v.press(key.VK_RETURN)
                wait("结余 22")
                shot(language + "-recalculated")
                v.click(61, 26)
                wait("共 3 笔 · 结余 21")
                time.sleep(0.35)
                v.click(215, 26)
                wait("共 2 笔 · 结余 22")
                time.sleep(0.35)
                v.click(375, 26)
                wait("共 1 笔 · 结余 -78")
                shot(language + "-filtered")
                v.click(375, 26)
                wait("共 2 笔 · 结余 22")
                assert '"kind":"binding"' not in (
                    out / f"{theme}-{language}-host.log"
                ).read_text(encoding="utf8")
                v.close()
                assert p.wait(6) == 0


for theme in ("dark", "light"):
    run(theme)
print("Bound form, list, chart, preview states, history and live model passed")
