"""Windows static scenarios and integrated template/data acceptance. No business services."""

import argparse
import ctypes
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

import win32con
import win32gui
from edit_run_automation import capture, connect, write_text
from project_navigation_win32 import View

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--light", action="store_true")
parser.add_argument("--ledger", action="store_true")
parser.add_argument("--hold", type=int, default=0)
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
project = output / "project"
project.mkdir(exist_ok=True)
main = 'component Main { Panel Root { Flex: 1; Padding: 16; TextBlock Status { Text: resource("script.message"); } TextBox Input { Text: "mock"; IsEnabled: resource("script.canEdit"); } Scroll Rows { Height: 180; Gap: 4; repeat row in model.items key row.key { TextBlock Item { Height: 32; Text: row.title; } } } } }'
if args.ledger:
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/ledger",
        project,
        dirs_exist_ok=True,
    )
    main = (project / "Main.gui").read_text(encoding="utf-8")
(project / "Main.gui").write_text(main, encoding="utf-8")
base = {
    "width": 540,
    "height": 400,
    "sample": {
        "items": [
            {"key": "a", "title": "Playlist / 播放列表"},
            {"key": "b", "title": "Ledger / 账本明细"},
        ]
    },
    "resources": {
        "script.message": "Ready",
        "script.canEdit": True,
        "script.loading": False,
    },
    "dark": not args.light,
}
if args.ledger:
    base = json.loads((project / "Main.preview.json").read_bytes())
    base["dark"] = not args.light
node_name = "Record" if args.ledger else "Item"
(project / "Main.preview.json").write_text(
    json.dumps(base, ensure_ascii=False), encoding="utf-8"
)
original = {p.name: p.read_bytes() for p in project.iterdir()}
for mode, count in [
    ("empty", 0),
    ("single", 1),
    ("many", 50),
    ("long", 2),
    ("missing", 2),
    ("loading", 2),
    ("error", 2),
    ("readonly", 2),
]:
    target = output / ("render-" + mode)
    target.mkdir(exist_ok=True)
    scene = project / (".scene-" + mode + ".json")
    scene.write_text(json.dumps({"design_sample": mode}), encoding="utf-8")
    with (output / (mode + ".log")).open("wb") as log:
        subprocess.run(
            [
                str(build / "simple-studio-preview.exe"),
                "--snapshot",
                str(project),
                "--project",
                str(project),
                "--entry",
                "Main.gui",
                "--review-export",
                str(target),
                "--scene-profile",
                str(scene),
            ],
            check=True,
            stdout=log,
            stderr=log,
            timeout=40,
        )
    view = json.loads((target / "view.json").read_text(encoding="utf-8"))
    items = [n for n in view["nodes"] if n["origin"]["name"] == node_name]
    assert len(items) == count, (mode, len(items))
    assert all(
        n["origin"]["source_digest"] and n["origin"]["source_begin"] > 0 for n in items
    )
    print(mode, "static instances:", count, flush=True)
assert all((project / name).read_bytes() == value for name, value in original.items())
print("static scenarios leave project files unchanged", flush=True)
command = [
    str(build / "simple-studio.exe"),
    "--project",
    str(project),
    "--entry",
    "Main.gui",
    "--automation",
    "m57-templates",
]
if args.light:
    command.append("--light")
env = dict(
    os.environ,
    XDG_STATE_HOME=str(output / "state"),
    XDG_CONFIG_HOME=str(output / "config"),
)
client = None
with (output / "studio.log").open("wb") as log:
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    (output / "studio.pid").write_text(str(process.pid))
    try:
        client = connect(
            "m57-templates",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (window,) = client.windows()

        def item(name):
            return window.find_one(automation_id=name)

        window.locator(automation_id="PreviewStatus").wait("visible", timeout=30)
        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus" and "已显示" in n["name"]
                for n in s["nodes"]
            ),
            timeout=40,
        )
        capture(window, output, "template-canvas")
        rendered = json.loads((output / "render-long/view.json").read_bytes())
        row = next(n for n in rendered["nodes"] if n["origin"]["name"] == node_name)
        canvas = item("ProjectCanvas").describe()["bounds"]
        view = View(process, "Simple Studio - Project")
        ctypes.windll.user32.SetForegroundWindow(view.window)
        time.sleep(0.3)
        x = canvas[0] + row["bounds"]["x"] + 20
        y = canvas[1] + row["bounds"]["y"] + 12
        view.click(x, y)
        time.sleep(0.2)
        point = round(x * view.scale) | (round(y * view.scale) << 16)
        win32gui.PostMessage(view.window, win32con.WM_LBUTTONDBLCLK, 1, point)
        win32gui.PostMessage(view.window, win32con.WM_LBUTTONUP, 0, point)
        window.locator(automation_id="Status").wait(
            lambda n: "已定位重复模板定义" in n["name"], timeout=30
        )
        capture(window, output, "template-definition")
        item("CodeView").invoke()
        ctypes.windll.user32.SetForegroundWindow(view.window)
        editor = window.locator(automation_id="source:Main.gui").wait("visible")
        editor.click()
        changed = (
            main.replace("Height: 36", "Height: 40")
            if args.ledger
            else main.replace("Height: 32", "Height: 36")
        )
        assert changed != main
        write_text(window, editor, changed)
        window.until(lambda _: editor.describe()["value"] == changed)
        item("Undo").invoke()
        window.until(lambda _: editor.describe()["value"] == main)
        assert (project / "Main.gui").read_text(encoding="utf-8") == main
        assert "Text: row.title" in editor.describe()["value"]
        item("Redo").invoke()
        window.until(lambda _: editor.describe()["value"] == changed)
        item("Save").invoke()
        window.until(
            lambda _: (project / "Main.gui").read_text(encoding="utf-8") == changed
        )
        saved = output / "saved-template"
        saved.mkdir(exist_ok=True)
        with (output / "saved-template.log").open("wb") as saved_log:
            subprocess.run(
                [
                    build / "simple-studio-preview.exe",
                    "--snapshot",
                    project,
                    "--project",
                    project,
                    "--entry",
                    "Main.gui",
                    "--review-export",
                    saved,
                ],
                check=True,
                stdout=saved_log,
                stderr=saved_log,
                timeout=40,
            )
        records = [
            n
            for n in json.loads((saved / "view.json").read_bytes())["nodes"]
            if n["origin"]["name"] == node_name
        ]
        assert len(records) == 2 and all(
            n["bounds"]["height"] == (40 if args.ledger else 36) for n in records
        )
        item("Undo").invoke()
        window.until(lambda _: editor.describe()["value"] == main)
        item("Save").invoke()
        window.until(
            lambda _: (project / "Main.gui").read_text(encoding="utf-8") == main
        )
        print(
            "saved template reload updates all rows; undo/save restores original sources",
            flush=True,
        )
        item("CanvasView").invoke()
        print(
            "repeated instance double-click locates template, edit/undo preserves binding",
            flush=True,
        )
        window.find_one(name="视图", role="Button", visible=True).invoke()
        window.locator(name__contains="场景画板", visible=True).wait("visible").invoke()
        window.locator(automation_id="Artboards").wait("visible", timeout=15)
        window.until(
            lambda s: any(
                n["automation_id"] == "ArtboardState0" and "当前批次" in n["name"]
                for n in s["nodes"]
            ),
            timeout=50,
        )
        item("ConfigureArtboards").invoke()
        window.locator(automation_id="ArtboardSampleMode").wait("visible")
        item("ArtboardSampleMode").expand()
        window.locator(role="Button", name="empty", visible=True).wait(
            "visible"
        ).invoke()
        capture(window, output, "sample-mode-settings")
        window.find_one(role="Button", name="应用场景", visible=True).invoke()
        window.locator(automation_id="ArtboardSettings").wait("hidden")
        window.until(
            lambda s: any(
                n["automation_id"] == "ArtboardState0" and "当前批次" in n["name"]
                for n in s["nodes"]
            ),
            timeout=50,
        )
        capture(window, output, "empty-artboard")
        assert all(
            (project / name).read_bytes() == value for name, value in original.items()
        )
        print("integrated sample selection leaves business files unchanged", flush=True)
        if args.hold:
            print("READY FOR VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold
            while time.monotonic() < end and not (output / "continue").exists():
                time.sleep(0.2)
        print("M57 Windows acceptance: passed", flush=True)
    except Exception:
        if client:
            try:
                capture(window, output, "failure")
                print(
                    [
                        (n["automation_id"], n["name"])
                        for n in window.snapshot()["nodes"]
                        if n["automation_id"].startswith("Artboard")
                    ],
                    flush=True,
                )
            except Exception as error:  # noqa: BLE001 - Preserve the original test failure.
                print("capture error:", error, flush=True)
        raise
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
