"""Acceptance for isolated edit/run, live property persistence and crash recovery."""

import argparse
import json
import os
import re
import signal
from pathlib import Path
import subprocess
import time

from PIL import Image, ImageGrab
from native_gui_automation import Client


def connect(app_id, devtools, process):
    deadline = time.monotonic() + 15
    while True:
        assert process.poll() is None, process.returncode
        try:
            return Client.connect(app_id, devtools=devtools)
        except (ConnectionError, RuntimeError, OSError):
            if time.monotonic() > deadline:
                raise
            time.sleep(0.1)


def write_text(window, element, text):
    element.focus()
    window.until(lambda _: element.describe()["text_input_ready"])
    element.key(65, 2)
    element.text(text)


def capture(window, output, name):
    sample = window.layout_stable()
    (output / (name + ".json")).write_text(
        json.dumps(sample, ensure_ascii=False), encoding="utf-8"
    )
    meta, pixels = window.capture()
    Image.frombytes("RGBA", (meta["width"], meta["height"]), pixels).save(
        output / (name + ".png")
    )
    # The shared canvas must appear in the framework capture. Keep desktop
    # composition too, including clipping, focus and host chrome.
    if os.environ.get("STUDIO_TEST_COMPOSITOR_CONTROL") and os.environ.get("ZCOMPSOCK"):
        subprocess.run(
            [
                os.environ["STUDIO_TEST_COMPOSITOR_CONTROL"],
                "-s",
                os.environ["ZCOMPSOCK"],
                "screenshot path=" + str(output / (name + "-desktop.png")),
            ],
            check=True,
            timeout=8,
            stdout=subprocess.DEVNULL,
        )
    elif os.name != "nt" and os.environ.get("LIBSIMPLE_PLATFORM_BACKEND") == "x11":
        ImageGrab.grab(xdisplay=os.environ["DISPLAY"]).save(
            output / (name + "-desktop.png")
        )
    elif os.environ.get("LIBSIMPLE_PLATFORM_BACKEND") == "wayland" and os.environ.get(
        "NIRI_SOCKET"
    ):
        subprocess.run(
            [
                "niri",
                "msg",
                "action",
                "screenshot-window",
                "--path",
                str(output / (name + "-desktop.png")),
            ],
            check=True,
            timeout=8,
        )


def make_project(output, light, language):
    project = output / "project"
    project.mkdir(parents=True, exist_ok=True)
    (project / "Main.gui").write_text(
        'import "Other.gui";\ncomponent Main {\n Panel Root { Padding: 20; Gap: 12; Flex: 1; Background: "#18212c";\n TextBlock Counter { Text: script.count; }\n Button Advance { Text: "Increment"; Width: 140; on Click { script.increment(); } }\n TextBox Draft { Text: "Keep this draft"; }\n Badge { }\n }\n}'.replace(
            "#18212c", "#f5f7fb" if light else "#18212c"
        ),
        encoding="utf-8",
    )
    (project / "Other.gui").write_text(
        'component Badge { TextBlock BadgeText { Text: "Imported badge"; } }',
        encoding="utf-8",
    )
    (project / "Main.preview.json").write_text(
        json.dumps(
            {
                "width": 480,
                "height": 360,
                "dark": not light,
                "sample": {},
                "resources": {"script.count": 0},
            }
        ),
        encoding="utf-8",
    )
    extension = ".lua" if language == "lua" else ".py"
    script = (
        """local Counter = simple.model { count = 0 }
function Counter.actions:increment() self.count = self.count + 1 end
return Counter
"""
        if language == "lua"
        else """from simple import Model, action
class Counter(Model):
    count: int = 0
    @action
    def increment(self):
        self.count += 1
"""
    )
    (project / ("model" + extension)).write_text(script, encoding="utf-8")
    (project / "app.json").write_text(
        json.dumps(
            {
                "applicationId": "studio.session.test",
                "mode": "gui",
                "script": {"entry": "model" + extension},
                "windows": [
                    {
                        "id": "main",
                        "page": "Main.gui",
                        "component": "Main",
                        "width": 480,
                        "height": 360,
                    }
                ],
            }
        ),
        encoding="utf-8",
    )
    return project


def exercise(
    studio,
    devtools,
    directory,
    light,
    language,
    native_input=False,
    initialize_input=None,
):
    output = directory / (language + ("-light" if light else "-dark"))
    output.mkdir(parents=True, exist_ok=True)
    project = make_project(output, light, language)
    app_id = "se-" + language[0] + str(int(light)) + "-" + str(os.getpid())
    args = [
        str(studio),
        "--project",
        str(project),
        "--entry",
        "Main.gui",
        "--automation",
        app_id,
        "--verbose",
    ]
    if light:
        args.append("--light")
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    with (output / "studio.log").open("wb") as log:
        process = subprocess.Popen(args, stdout=log, stderr=log, env=env)
    parent = child = None
    try:
        parent = connect(app_id, devtools, process)
        (workbench,) = parent.windows()
        workbench.layout_stable()
        native_keyboard = (
            initialize_input(process.pid, workbench) if initialize_input else None
        )
        workbench.find_one(automation_id="SplitView").invoke()
        workbench.layout_stable()
        source = workbench.find_one(automation_id="source:Main.gui")
        source.focus()
        source.key(296, 2)
        workbench.locator(automation_id="PreviewStatus").wait(
            lambda n: "预览已显示" in n["value"], timeout=15
        )
        child = connect(app_id + "-preview", devtools, process)
        (window,) = child.windows()

        def control(name):
            return window.find_one(automation_id=name)

        def xdo(*args):
            if native_keyboard and args[0] in ("key", "type", "mousemove"):
                native_keyboard(*args)
                return ""
            return subprocess.check_output(
                ["xdotool", *map(str, args)], text=True, timeout=8
            ).strip()

        def native_click(element, parent_window=False):
            xid = xdo(
                "search",
                "--name",
                "^Simple Studio - Project$",
            ).splitlines()[-1]
            x, y, width, height = element.describe()["bounds"]
            if not parent_window:
                cx, cy, cw, ch = workbench.find_one(
                    automation_id="ProjectCanvas"
                ).describe()["bounds"]
                x, y, width, height = (
                    cx + x * cw / 480,
                    cy + y * ch / 360,
                    width * cw / 480,
                    height * ch / 360,
                )
            xdo(
                "mousemove",
                "--window",
                xid,
                round(x + width / 2),
                round(y + height / 2),
                "click",
                1,
            )

        def host_write_text(element, value):
            if not native_input:
                write_text(workbench, element, value)
                return
            native_click(element, parent_window=True)
            xdo("key", "ctrl+a")
            xdo("type", "--clearmodifiers", "--delay", "20", value)

        def source(file="Main.gui"):
            return workbench.find_one(automation_id="source:" + file)

        def select(label):
            workbench.locator(name=label, role="ListItem").wait(
                "visible", timeout=12
            ).click()
            workbench.layout_stable()

        def property_edit(name, value):
            search = workbench.find_one(automation_id="AttributeSearch")
            host_write_text(search, name)
            workbench.locator(automation_id="Properties").wait("enabled", timeout=12)
            field = workbench.locator(automation_id="value." + name).wait(
                "enabled", timeout=12
            )
            host_write_text(field, value)
            if native_input:
                native_click(
                    workbench.find_one(automation_id="ApplyAttribute"),
                    parent_window=True,
                )
            else:
                field.key(257)

        assert not any(
            n["automation_id"].startswith("Session") for n in window.snapshot()["nodes"]
        )
        workbench.locator(automation_id="ProjectCanvas").wait("visible")
        window.locator(automation_id="Root").wait(
            lambda n: abs(n["bounds"][3] - 360) < 1
        )
        assert workbench.find_one(automation_id="InsertNode").info["enabled"]
        capture(workbench, output, "edit-workbench")
        capture(window, output, "edit-canvas")
        select("Advance · Button")
        original_width = workbench.find_one(automation_id="ProjectCanvas").describe()[
            "bounds"
        ][2]
        workbench.find_one(automation_id="ZoomIn").click()
        workbench.locator(automation_id="ProjectCanvas").wait(
            lambda n: n["bounds"][2] > original_width * 1.2
        )
        window.layout_stable()
        control("Advance").click()
        workbench.locator(automation_id="SelectionLabel").wait(
            lambda n: n["value"] == "Advance"
        )
        assert control("Counter").describe()["value"] == "0"
        window.layout_stable()
        workbench.find_one(automation_id="ZoomOut").click()
        workbench.locator(automation_id="ProjectCanvas").wait(
            lambda n: n["bounds"][2] < original_width * 1.05
        )
        # Existing canvas gestures consume the worker's exact layout; no local project controls exist.
        workbench.layout_stable()
        print("integrated edit mounted and scaled picking passed", flush=True)
        workbench.find_one(automation_id="Preview").click()
        workbench.locator(automation_id="PickElement").wait("enabled", timeout=12)
        if native_input:
            native_click(control("Advance"))
        else:
            control("Advance").click()
        window.locator(automation_id="Counter").wait(
            lambda n: n["value"] == "1", timeout=10
        )
        for name in ("InsertNode", "DeleteNode", "MoveUp", "MoveDown"):
            assert not workbench.find_one(automation_id=name).info["enabled"], name
        workbench.find_one(automation_id="ProjectCanvas").focus()
        draft = control("Draft")
        if native_input:
            native_click(draft)
            workbench.until(
                lambda _: workbench.find_one(automation_id="ProjectCanvas").describe()[
                    "text_input_ready"
                ]
            )
            xdo("key", "ctrl+a")
            xdo("type", "--clearmodifiers", "--delay", "20", "Unsaved runtime input")
            window.locator(automation_id="Draft").wait(
                lambda n: n["value"] == "Unsaved runtime input"
            )
        else:
            draft.focus()
            canvas_input = workbench.find_one(automation_id="ProjectCanvas")
            canvas_input.focus()
            workbench.until(lambda _: canvas_input.describe()["text_input_ready"])
            canvas_input.key(65, 2)
            canvas_input.text("跨进程文字输入")
            window.locator(automation_id="Draft").wait(
                lambda n: n["value"] == "跨进程文字输入"
            )
            canvas_input.key(65, 2)
            canvas_input.text("Unsaved runtime input")
            window.locator(automation_id="Draft").wait(
                lambda n: n["value"] == "Unsaved runtime input"
            )
        draft_id = draft.info["node"]
        if native_input:
            xdo("key", "F6")
        else:
            workbench.find_one(automation_id="ProjectCanvas").key(295)
        workbench.until(
            lambda sample: any(
                n["focused"] and n["automation_id"] != "ProjectCanvas"
                for n in sample["nodes"]
            )
        )
        if native_input:
            parent_xid = xdo(
                "search", "--name", "^Simple Studio - Project$"
            ).splitlines()[-1]
            # A real shortcut must reach the workbench after F6; checking the
            # exact XID would reject its legitimate text-input receiver window.
            xdo("key", "ctrl+shift+p")
            workbench.locator(automation_id="Status").wait(
                lambda n: n["value"] == "命令面板"
            )
            xdo("key", "Escape")
            # Subsequent property operations use the parent automation endpoint;
            # move the OS pointer back as a real property-panel click would.
            xdo("mousemove", "--window", parent_xid, "950", "170")
        workbench.find_one(automation_id="PickElement").click()
        # A picked click must select without invoking the script action.
        time.sleep(0.3)
        control("Advance").click()
        workbench.locator(automation_id="SelectionLabel").wait(
            lambda n: n["value"] == "Advance"
        )
        assert control("Counter").describe()["value"] == "1"
        property_edit("Text", "Changed while running")
        window.locator(automation_id="Advance").wait(
            lambda n: n["value"] == "Changed while running", timeout=12
        )
        assert control("Counter").describe()["value"] == "1"
        assert control("Draft").describe()["node"] == draft_id
        assert control("Draft").describe()["value"] == "Unsaved runtime input"
        assert "Changed while running" not in (project / "Main.gui").read_text(
            encoding="utf-8"
        )
        workbench.locator(automation_id="source:Main.gui").wait(
            lambda n: "Changed while running" in n["value"]
        )
        print("live property and runtime input retained", flush=True)
        property_edit("MinHeight", "60")
        window.locator(automation_id="Advance").wait(
            lambda n: n["bounds"][3] >= 60, timeout=12
        )
        property_edit("MaxHeight", "20")
        invalid = workbench.locator(automation_id="value.MaxHeight").wait(
            lambda n: n["error"], timeout=12
        )
        invalid.key(256)
        assert "MaxHeight: 20" not in source().describe()["value"]
        source().focus()
        source().key(90, 2)
        window.locator(automation_id="Advance").wait(
            lambda n: n["bounds"][3] < 60, timeout=12
        )
        source().focus()
        source().key(90, 2)
        window.locator(automation_id="Advance").wait(
            lambda n: n["value"] == "Increment", timeout=12
        )
        assert control("Draft").describe()["value"] == "Unsaved runtime input"
        source().key(89, 2)
        window.locator(automation_id="Advance").wait(
            lambda n: n["value"] == "Changed while running", timeout=12
        )
        assert control("Counter").describe()["value"] == "1"
        workbench.find_one(automation_id="Save").click()
        workbench.until(
            lambda _: "Changed while running"
            in (project / "Main.gui").read_text(encoding="utf-8")
        )
        print(
            "multiple edits, validation, undo, redo and source save passed", flush=True
        )
        capture(workbench, output, "runtime-workbench")
        capture(window, output, "runtime-canvas")
        select("Counter · TextBlock")
        host_write_text(workbench.find_one(automation_id="AttributeSearch"), "Text")
        bound = workbench.locator(automation_id="value.Text").wait("visible")
        assert bound.info["read_only"] or not bound.info["enabled"], bound.info
        control("BadgeText").click()
        workbench.locator(automation_id="SelectionLabel").wait(
            lambda n: n["value"] == "BadgeText"
        )
        property_edit("Text", "Saved imported property")
        window.locator(automation_id="BadgeText").wait(
            lambda n: n["value"] == "Saved imported property", timeout=12
        )
        workbench.find_one(automation_id="Save").click()
        workbench.until(
            lambda _: "Saved imported property"
            in (project / "Other.gui").read_text(encoding="utf-8")
        )
        print("binding protected and imported definition saved", flush=True)
        workbench.find_one(automation_id="StopPreview").click()
        workbench.locator(automation_id="PickElement").wait(
            lambda n: not n["enabled"], timeout=12
        )
        # Edit mode follows the imported document that is now active.
        child.close()
        child = None
        workbench.locator(automation_id="PreviewStatus").wait(
            lambda n: "预览已显示    Badge " in n["value"], timeout=12
        )
        with connect(app_id + "-preview", devtools, process) as badge:
            badge.windows()[0].locator(automation_id="BadgeText").wait(
                lambda n: n["value"] == "Saved imported property"
            )
        # Pick a root in the entry document, then use the workbench's existing toolbox.
        tabs = [
            n
            for n in workbench.snapshot()["nodes"]
            if n["role"] == "Button"
            and n["name"].startswith("Dock tab doc-")
            and "Main.gui" in n["value"]
        ]
        assert len(tabs) == 1
        workbench.find_one(name=tabs[0]["name"], role="Button").click()
        workbench.locator(automation_id="PreviewStatus").wait(
            lambda n: "预览已显示    Main " in n["value"], timeout=12
        )
        child = connect(app_id + "-preview", devtools, process)
        (window,) = child.windows()
        window.locator(automation_id="Counter").wait(lambda n: n["value"] == "0")
        select("Root · Panel")
        workbench.locator(automation_id="InsertNode").wait("enabled")
        workbench.find_one(automation_id="InsertNode").click()
        workbench.locator(automation_id="source:Main.gui").wait(
            lambda n: len(re.findall(r"\bButton\s", n["value"])) == 2
        )
        script_path = project / ("model.lua" if language == "lua" else "model.py")
        script_path.write_text(
            script_path.read_text(encoding="utf-8")
            .replace("self.count + 1", "self.count + 2")
            .replace("self.count += 1", "self.count += 2"),
            encoding="utf-8",
        )
        workbench.find_one(automation_id="Preview").click()
        workbench.locator(automation_id="PickElement").wait("enabled", timeout=12)
        control("Advance").click()
        window.locator(automation_id="Counter").wait(lambda n: n["value"] == "2")
        print("fresh script snapshot on next run passed", flush=True)
        # Only terminate the PID published by this task-owned workbench.
        log_text = (output / "studio.log").read_text(encoding="utf-8")
        pid = int(re.findall(r"preview_pid=(\d+)", log_text)[-1])
        assert pid != process.pid
        child.close()
        child = None
        os.kill(pid, signal.SIGTERM)
        workbench.locator(automation_id="PreviewStatus").wait(
            lambda n: "异常退出" in n["value"], timeout=12
        )
        assert process.poll() is None
        assert len(re.findall(r"\bButton\s", source().describe()["value"])) == 2
        workbench.find_one(automation_id="Preview").click()
        child = connect(app_id + "-preview", devtools, process)
        (window,) = child.windows()
        window.locator(automation_id="Advance").wait(
            lambda n: n["value"] == "Changed while running", timeout=12
        )
        window.locator(automation_id="Counter").wait(lambda n: n["value"] == "0")
        capture(workbench, output, "crash-recovered-workbench")
        capture(window, output, "crash-recovered-canvas")
        workbench.find_one(automation_id="StopPreview").click()
        workbench.locator(automation_id="PickElement").wait(lambda n: not n["enabled"])
        source().focus()
        source().key(90, 2)
        workbench.locator(automation_id="source:Main.gui").wait(
            lambda n: len(re.findall(r"\bButton\s", n["value"])) == 1
        )
        if workbench.find_one(automation_id="Save").info["enabled"]:
            workbench.find_one(automation_id="Save").click()
        child.close()
        child = None
        workbench.manage("window_close")
        parent.close()
        parent = None
        assert process.wait(10) == 0
        print(
            language,
            "light" if light else "dark",
            "integrated edit/run, state retention, persistence and crash recovery passed",
            flush=True,
        )
    finally:
        if child is not None:
            try:
                capture(window, output, "failure-canvas")
            except (RuntimeError, ConnectionError, TimeoutError):
                pass
            child.close()
        if parent is not None:
            try:
                capture(workbench, output, "failure-workbench")
                print(
                    "status",
                    [
                        (n["automation_id"], n["value"])
                        for n in workbench.snapshot()["nodes"]
                        if n["automation_id"]
                        in ("PreviewStatus", "DesignStatus", "Status")
                    ],
                    flush=True,
                )
            except (RuntimeError, ConnectionError, TimeoutError):
                pass
            parent.close()
        if process.poll() is None:
            process.terminate()
            process.wait(8)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--language", choices=("lua", "python"), default="lua")
    parser.add_argument("--light", action="store_true")
    parser.add_argument(
        "--native-input",
        action="store_true",
        help="Use real X11 pointer and keyboard for runtime input at 96 DPI",
    )
    args = parser.parse_args()
    exercise(
        args.studio.resolve(),
        args.devtools.resolve(),
        args.output.resolve(),
        args.light,
        args.language,
        args.native_input,
    )
