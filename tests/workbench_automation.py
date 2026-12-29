"""Validate workbench geometry and input through the public NativeGui endpoint."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

from PIL import Image
from native_gui_automation import Client


def contained(item):
    x, y, width, height = item["bounds"]
    cx, cy, cw, ch = item["clip"]
    assert item["visible"] and width > 0 and height > 0, item
    assert cx <= x + 1 and cy <= y + 1, item
    assert cx + cw >= x + width - 1 and cy + ch >= y + height - 1, item


def exercise(studio, devtools, output, light):
    theme = "light" if light else "dark"
    output = output / theme
    output.mkdir(parents=True)
    project = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter", output / "project"
    )
    main = project / "Main.gui"
    main.write_text(
        'import "Other.gui";\n' + main.read_text(encoding="utf-8"), encoding="utf-8"
    )
    (project / "Other.gui").write_text(
        'component Other { Panel OtherRoot { TextBlock { Text: "Other page"; } } }',
        encoding="utf-8",
    )
    original = main.read_bytes()
    app_id = "studio-workbench-" + theme + "-" + str(os.getpid())
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    command = [
        str(studio),
        "--project",
        str(project),
        "--entry",
        "Main.gui",
        "--automation",
        app_id,
    ]
    if light:
        command.append("--light")
    with (output / "studio.log").open("wb") as log:
        process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    client = None
    try:
        deadline = time.monotonic() + 12
        while client is None:
            assert process.poll() is None, (output / "studio.log").read_text(
                encoding="utf-8"
            )
            try:
                client = Client.connect(app_id, devtools=devtools)
            except (ConnectionError, RuntimeError):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)
        (window,) = client.windows()

        def control(name):
            return window.find_one(automation_id=name)

        def shot(name):
            sample = window.layout_stable()
            (output / (name + ".json")).write_text(
                json.dumps(sample, ensure_ascii=False), encoding="utf-8"
            )
            metadata, pixels = window.capture()
            Image.frombytes(
                "RGBA", (metadata["width"], metadata["height"]), pixels
            ).save(output / (name + ".png"))
            return sample

        shot("default-design")
        assert control("Artboard").info["visible"]
        assert not control("source:Main.gui").info["visible"]
        control("CodeView").click()
        window.layout_stable()
        source = control("source:Main.gui")
        source_identity = source.info["node"]
        source.focus()
        source.key(268, 2)  # Home with Control.
        window.locator(automation_id="source:Main.gui").wait(
            lambda n: n["text_input_ready"]
        )
        source.text("// retained draft\n")
        window.until(
            lambda _: "retained draft" in control("source:Main.gui").info["value"]
        )
        shot("source")
        control("SplitView").click()
        shot("split")
        for name in (
            "Toolbox",
            "InsertNode",
            "Artboard",
            "GapLess",
            "GapMore",
            "source:Main.gui",
        ):
            contained(control(name).info)
        canvas, editor = control("Artboard").info["bounds"], source.describe()["bounds"]
        assert canvas[0] >= editor[0] and canvas[1] + canvas[3] <= editor[1], (
            canvas,
            editor,
        )
        assert not control("Outline").info["visible"]
        control("CanvasView").click()
        shot("canvas")
        assert not control("source:Main.gui").info["visible"]
        for name in ("Toolbox", "InsertNode", "PropertyGrid", "Artboard"):
            contained(control(name).info)
        control("SplitView").click()
        window.layout_stable()
        assert control("source:Main.gui").info["node"] == source_identity
        assert "retained draft" in control("source:Main.gui").info["value"]
        control("ZoomIn").click()
        window.locator(automation_id="ScaleLabel").wait(lambda n: n["value"] != "100%")
        control("CodeView").click()
        window.layout_stable()
        assert (
            not control("Artboard").info["visible"]
            and control("Outline").info["visible"]
        )
        if not control("Files").info["visible"]:
            control("Explorer").invoke()
        window.locator(automation_id="Files").wait("visible")
        window.find_one(role="Button", name__contains="Other.gui").select()
        window.locator(automation_id="Artboard").wait("visible")
        window.layout_stable()
        assert not control("source:Other.gui").info["visible"]
        control("SplitView").invoke()
        shot("other-split")
        assert control("Artboard").info["visible"]
        control("CodeView").click()
        window.layout_stable()
        if not control("Files").info["visible"]:
            control("Explorer").invoke()
        window.locator(automation_id="Files").wait("visible")
        window.find_one(role="Button", name__contains="Main.gui").select()
        window.locator(automation_id="source:Main.gui").wait("visible")
        control("SplitView").click()
        window.layout_stable()
        window.locator(automation_id="ScaleLabel").wait(lambda n: n["value"] != "100%")
        control("CodeView").click()
        window.layout_stable()
        source = control("source:Main.gui")
        source.focus()
        source.key(90, 2)  # Z with Control.
        window.until(
            lambda _: "retained draft" not in control("source:Main.gui").info["value"]
        )
        assert main.read_bytes() == original
        files = control("Files")
        files.focus()
        files.key(299, 1)  # Platform::Key::F10 with Shift.
        menu = window.locator(name="询问 Studio 助手", visible=True).wait("visible")
        menu.click()
        window.locator(automation_id="StudioAssistantWeb").wait("visible", timeout=20)
        control("SplitView").click()
        window.layout_stable()
        host, canvas = control("StudioAssistantWeb").info, control("Artboard").info
        assert host["bounds"][1] < canvas["bounds"][1], (host, canvas)
        assert host["bounds"][3] > canvas["bounds"][3], (host, canvas)
        shot("assistant-split")  # Native frame excludes the embedded browser's pixels.
        control("CodeView").click()
        window.layout_stable()
        control("source:Main.gui").focus()
        window.trace_start()
        control("source:Main.gui").key(299, 1)
        (output / "source-context-trace.json").write_text(
            json.dumps(window.trace_stop(), ensure_ascii=False), encoding="utf-8"
        )
        shot("source-context")
        window.locator(name="询问 Studio 助手", visible=True).wait("visible").click()
        window.layout_stable()
        window.manage("maximize")
        shot("maximized")
        window.manage("restore")
        shot("restored")
        # Return from the embedded browser to the native properties pane before editing.
        control("Inspect").invoke()
        window.locator(automation_id="StudioAssistantWeb").wait("hidden")
        # The close-project command uses the same dirty confirmation as window exit.
        source = control("source:Main.gui")
        source.focus()
        window.locator(automation_id="source:Main.gui").wait(
            lambda n: n["text_input_ready"]
        )
        source.key(268, 2)
        window.locator(automation_id="source:Main.gui").wait(
            lambda n: n["text_input_ready"]
        )
        source.text("// close project draft\n")
        window.until(lambda _: "close project draft" in source.describe()["value"])
        control("FileMenu").click()
        control("CloseProject").click()
        window.locator(automation_id="Confirm").wait("visible")
        assert "关闭项目" in control("Question").info["value"]
        shot("close-project-confirm")
        control("Cancel").click()
        assert "close project draft" in source.describe()["value"]
        control("FileMenu").click()
        control("CloseProject").click()
        window.locator(automation_id="Confirm").wait("visible")
        control("Discard").click()
        client.close()
        client = None
        deadline = time.monotonic() + 15
        while client is None:
            assert process.poll() is None
            try:
                candidate = Client.connect(app_id, devtools=devtools)
                (next_window,) = candidate.windows()
                next_window.find_one(automation_id="ProjectDirectory")
                client = candidate
                window = next_window
            except (ConnectionError, RuntimeError, LookupError):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)
        shot("start-page")
        control("FileMenu").click()
        assert not control("CloseProject").info["enabled"]
        control("FileMenu").click()
        control("ProjectDirectory").focus()
        window.locator(automation_id="ProjectDirectory").wait(
            lambda n: n["text_input_ready"]
        )
        control("ProjectDirectory").text(str(output / "missing-project"))
        window.find_one(name="打开项目", pattern="Invoke", visible=True).click()
        assert "app.json" in control("Status").describe()["value"]
        assert process.poll() is None
        window.manage("window_close")
        client.close()
        client = None
        assert process.wait(10) == 0
        assert main.read_bytes() == original
        for line in (output / "studio.log").read_text(encoding="utf-8").splitlines():
            assert not line.strip() or (
                line.startswith("[libsimple.gui.render] [Info ")
                and "native Vulkan device:" in line
            ), line
        print(
            theme,
            "geometry, input, mode/document retention, context menu and lifecycle passed",
        )
    finally:
        if client is not None:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(8)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    for light in (False, True):
        exercise(
            args.studio.resolve(), args.devtools.resolve(), args.output.resolve(), light
        )
