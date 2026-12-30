"""Trusted project host integration in an isolated Windows Studio session."""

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
parser.add_argument("host", type=Path)
parser.add_argument("music", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--page", default="Settings")
parser.add_argument("--light", action="store_true")
parser.add_argument("--language", choices=("zh-CN", "en"))
parser.add_argument("--hold", type=int, default=0)
parser.add_argument("--hold-run", type=int, default=0)
parser.add_argument("--crash", action="store_true")
parser.add_argument("--menu-edge", action="store_true")
args = parser.parse_args()
build, host, music, output = (
    args.build.resolve(),
    args.host.resolve(),
    args.music.resolve(),
    args.output.resolve(),
)
output.mkdir(parents=True, exist_ok=True)
project = output / "project"
shutil.copytree(music / "assets/native", project, dirs_exist_ok=True)
page = args.page
config = {
    "width": 900 if page in ("Footer", "Rows") else 720,
    "height": 420 if page == "Rows" else 220 if page == "Footer" else 580,
    "font_family": "Segoe UI",
    "font_size": 14,
    "language": args.language or ("en" if args.light else "zh-CN"),
    "dark": not args.light,
}
if page == "Rows":
    config["component"] = "TrackViewport"
(project / (page + ".preview.json")).write_text(json.dumps(config), encoding="utf-8")
original = {p.name: p.read_bytes() for p in project.glob("*.gui")}
command = [
    str(build / "simple-studio.exe"),
    "--project",
    str(project),
    "--entry",
    page + ".gui",
    "--preview-host",
    str(host),
    "--automation",
    "m59-native",
]
if args.light:
    command.append("--light")
env = dict(
    os.environ,
    XDG_STATE_HOME=str(output / "state"),
    XDG_CONFIG_HOME=str(output / "config"),
    SIMPLE_MUSIC_SILENT="1",
    SIMPLE_MUSIC_TESTING="1",
    SIMPLE_MUSIC_TEST_DATA=str(output / "data"),
)
client = remote = None
with (output / "studio.log").open("wb") as log:
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    try:
        client = connect(
            "m59-native",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (window,) = client.windows()

        def item(name):
            return window.find_one(automation_id=name)

        item("EditSession").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus" and "已显示" in n["name"]
                for n in s["nodes"]
            ),
            timeout=50,
        )
        print("native host embedded edit:", page, flush=True)
        capture(window, output, "embedded-edit")
        window.find_one(name="适应", role="Button", visible=True).invoke()
        item("Preview").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus" and "运行模式" in n["name"]
                for n in s["nodes"]
            ),
            timeout=25,
        )
        remote = connect(
            "m59-native-preview",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (preview,) = remote.windows()
        if page == "Footer":
            preview.find_one(name="Play", visible=True).click()
            preview.locator(name="Pause", visible=True).wait("visible")
            print("silent local play action changed label", flush=True)
            window.locator(
                role="ListItem", name__contains="Title ·", visible=True
            ).wait("visible", timeout=15).select()
            window.locator(automation_id="SelectionLabel").wait(
                lambda n: n["value"] == "Title", timeout=12
            )
            item("AttributeSearch").set_value("FontSize")
            field = window.locator(automation_id="value.FontSize").wait(
                "enabled", timeout=12
            )
            field.set_value("18")
            field.focus()
            field.key(257)
            window.locator(automation_id="source:Footer.gui").wait(
                lambda n: "FontSize: 18" in n["value"], timeout=12
            )
            assert preview.find_one(name="Pause", visible=True)
            assert "FontSize: 18" not in (project / "Footer.gui").read_text(
                encoding="utf-8"
            )
            capture(window, output, "native-live-property")
            item("Undo").invoke()
            window.locator(automation_id="source:Footer.gui").wait(
                lambda n: (
                    n["value"]
                    == original["Footer.gui"].decode("utf-8").replace("\r\n", "\n")
                ),
                timeout=12,
            )
            assert preview.find_one(name="Pause", visible=True)
            print(
                "native property edit/undo retains running model and leaves disk unchanged",
                flush=True,
            )
        if page == "Rows":
            list = preview.find_one(automation_id="StudioPlaylist")
            before = preview.snapshot()
            assert any(
                n["visible"] and "Studio track" in n["name"] for n in before["nodes"]
            )
            preview.find_one(automation_id="StudioPlaylist").scroll_to(35)
            preview.until(
                lambda s: any(
                    n["visible"] and "Studio track 36" in n["name"] for n in s["nodes"]
                ),
                timeout=15,
            )
            time.sleep(0.3)
            print("virtual playlist row 36 visible after scroll", flush=True)
            if args.menu_edge:
                view = View(process, "Simple Studio - Project")
                win32gui.SetWindowPos(
                    view.window,
                    0,
                    0,
                    0,
                    round(960 * view.scale),
                    round(680 * view.scale),
                    win32con.SWP_NOMOVE
                    | win32con.SWP_NOZORDER
                    | win32con.SWP_NOACTIVATE,
                )
                window.layout_stable()
                window.find_one(name="适应", role="Button", visible=True).invoke()
                window.layout_stable()
                canvas = item("ProjectCanvas").describe()["bounds"]
                preview.find_one(automation_id="StudioPlaylist").scroll_to(35)
                row = (
                    preview.locator(name="Studio track 40", role="Text", visible=True)
                    .wait("visible", timeout=10)
                    .describe()["bounds"]
                )
                zoom = canvas[2] / config["width"]
                x = canvas[0] + (row[0] + row[2] - 10) * zoom
                y = canvas[1] + (row[1] + row[3] / 2) * zoom
                point = round(x * view.scale) | (round(y * view.scale) << 16)
                win32gui.PostMessage(view.window, win32con.WM_MOUSEMOVE, 0, point)
                win32gui.PostMessage(view.window, win32con.WM_RBUTTONDOWN, 2, point)
                win32gui.PostMessage(view.window, win32con.WM_RBUTTONUP, 0, point)
                preview.locator(
                    name="Song information"
                    if config["language"] == "en"
                    else "歌曲信息",
                    visible=True,
                ).wait("visible", timeout=10)
                capture(window, output, "edge-menu-workbench")
                capture(preview, output, "edge-menu-host")
                caption = (
                    "Song information" if config["language"] == "en" else "歌曲信息"
                )
                first = preview.find_one(name=caption, visible=True)
                first.wheel(-120)
                preview.layout_stable()
                capture(window, output, "edge-semantic-wheel")
                capture(preview, output, "edge-semantic-wheel-host")
                print("EDGE SEMANTIC WHEEL CAPTURED", flush=True)
                remove = (
                    "Remove from queue" if config["language"] == "en" else "从队列移除"
                )
                preview.locator(name=remove, visible=True).wait(
                    "visible", timeout=8
                ).invoke()
                preview.until(
                    lambda s: any(
                        n["visible"] and n["name"] == "Offline · queue"
                        for n in s["nodes"]
                    ),
                    timeout=8,
                )
                win32gui.PostMessage(view.window, win32con.WM_RBUTTONDOWN, 2, point)
                win32gui.PostMessage(view.window, win32con.WM_RBUTTONUP, 0, point)
                first = preview.locator(name=caption, visible=True).wait(
                    "visible", timeout=8
                )
                rect = first.describe()["bounds"]
                px = round((canvas[0] + (rect[0] + rect[2] / 2) * zoom) * view.scale)
                py = round((canvas[1] + (rect[1] + rect[3] / 2) * zoom) * view.scale)
                sx, sy = win32gui.ClientToScreen(view.window, (px, py))
                win32gui.PostMessage(
                    view.window, win32con.WM_MOUSEMOVE, 0, px | (py << 16)
                )
                win32gui.PostMessage(
                    view.window,
                    win32con.WM_MOUSEWHEEL,
                    -360 << 16,
                    (sx & 0xFFFF) | ((sy & 0xFFFF) << 16),
                )
                time.sleep(0.5)
                capture(window, output, "edge-native-wheel")
                capture(preview, output, "edge-native-wheel-host")
                assert preview.find_all(name=remove, visible=True)
                assert preview.find_all(name="Studio track 36", visible=True)
                print(
                    "edge menu scroll reaches last item without scrolling playlist",
                    flush=True,
                )
                print("EDGE MENU CAPTURED", flush=True)
                if args.hold_run:
                    end = time.monotonic() + args.hold_run
                    while (
                        time.monotonic() < end
                        and not (output / "continue-edge").exists()
                    ):
                        time.sleep(0.2)
                preview.find_one(name=remove, visible=True).invoke()
        if page == "Settings":
            preview.find_one(automation_id="crossfade_enabled").scroll_into_view()
            preview.find_one(automation_id="crossfade_enabled", visible=True).click()
            print("native settings toggle hit", flush=True)
        if page == "Processing":
            before = sum(
                n["name"] in ("On", "已开启") for n in preview.snapshot()["nodes"]
            )
            preview.find_one(automation_id="enabled", visible=True).click()
            preview.until(
                lambda s: (
                    sum(n["name"] in ("On", "已开启") for n in s["nodes"]) > before
                )
            )
            print("native processing enabled with visible state feedback", flush=True)
        capture(window, output, "embedded-run")
        if args.hold_run:
            print("READY FOR RUNNING VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold_run
            while time.monotonic() < end and not (output / "continue-run").exists():
                time.sleep(0.2)
            capture(window, output, "reviewed-run")
        item("StopPreview").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus" and "编辑模式" in n["name"]
                for n in s["nodes"]
            ),
            timeout=25,
        )
        remote.close()
        remote = None
        assert all(
            (project / name).read_bytes() == data for name, data in original.items()
        )
        print("stop reset and business sources unchanged", flush=True)
        if args.crash:
            source = item("source:" + page + ".gui")
            item("CodeView").invoke()
            draft = (project / (page + ".gui")).read_text(
                encoding="utf-8"
            ) + "\n// unsaved Studio recovery marker\n"
            write_text(window, source, draft)
            time.sleep(0.5)
            logs = sorted(
                (output / "state/simple-studio/preview").glob("*.jsonl"),
                key=lambda p: p.stat().st_mtime,
            )
            events = [
                json.loads(line)
                for line in logs[-1].read_text(encoding="utf-8").splitlines()
            ]
            pid = next(e["pid"] for e in reversed(events) if e.get("pid", 0) > 0)
            subprocess.run(
                ["taskkill", "/PID", str(pid), "/F"],
                check=True,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            window.until(
                lambda s: any(
                    n["automation_id"] == "PreviewStatus"
                    and ("退出" in n["name"] or "断开" in n["name"])
                    for n in s["nodes"]
                ),
                timeout=20,
            )
            assert source.describe()["value"] == draft
            assert process.poll() is None
            item("EditSession").invoke()
            window.until(
                lambda s: any(
                    n["automation_id"] == "PreviewStatus" and "已显示" in n["name"]
                    for n in s["nodes"]
                ),
                timeout=45,
            )
            assert source.describe()["value"] == draft
            assert (project / (page + ".gui")).read_bytes() == original[page + ".gui"]
            capture(window, output, "crash-restarted")
            print(
                "test host killed and restarted, Studio draft retained and disk unchanged",
                flush=True,
            )

        if args.hold:
            print("READY FOR VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold
            while time.monotonic() < end and not (output / "continue").exists():
                time.sleep(0.2)
        print("M59 Windows acceptance:", page, "passed", flush=True)
    except Exception:
        if client:
            try:
                capture(window, output, "failure")
            except Exception as error:  # noqa: BLE001 - Preserve the original test failure.
                print("capture error:", error, flush=True)
        raise
    finally:
        if remote:
            remote.close()
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
