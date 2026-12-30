"""M51 native designer acceptance on an isolated Linux Wayland desktop."""

import argparse
from contextlib import ExitStack
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from edit_run_automation import capture, connect, write_text

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "libsimple/tests/platform_tests"))
from private_wayland_display import headless_display


def until(check, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = check()
        if result:
            return result
        time.sleep(0.08)
    raise TimeoutError("Expected M51 state")


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def exercise(args):
    build, output = args.build.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    project = output / "project"
    project.mkdir(exist_ok=True)
    main = """import "Other.gui";
component Main {
 Canvas Root { Width: 800; Height: 1200;
  TextBlock Heading { Canvas.X: 24; Canvas.Y: 24; Width: 220; Height: 48; Text: "设置"; }
  TextBlock Lower { Canvas.X: 24; Canvas.Y: 100; Width: 220; Height: 48; Text: "下层"; }
  TextBlock Upper { Canvas.X: 24; Canvas.Y: 100; Width: 220; Height: 48; Text: "上层"; }
  Panel Group { Canvas.X: 300; Canvas.Y: 100; Width: 220; Height: 240; }
 }
}"""
    (project / "Main.gui").write_text(main)
    (project / "Other.gui").write_text(
        'component Other { TextBlock OtherLabel { Text: trn("Other", "Others", 1); } }'
    )
    settings = (
        "component Settings { Canvas SettingsRoot { Width: 800; Height: 1200; } }"
    )
    (project / "Settings.gui").write_text(settings)
    workspace = output / "session.workspace"
    devtools = (
        build / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools"
    )
    with ExitStack() as stack:
        env, control = stack.enter_context(
            headless_display(
                args.compositor,
                args.controller,
                output / "desktop",
                1440,
                1000,
                1,
                renderer="gles2",
            )
        )
        # Keep application IPC paths below the Unix socket path limit. The
        # Wayland connection still targets the private compositor explicitly.
        display = str(Path(env["XDG_RUNTIME_DIR"]) / env["WAYLAND_DISPLAY"])
        runtime = stack.enter_context(tempfile.TemporaryDirectory(prefix="s-"))
        env.update(
            XDG_STATE_HOME=str(output / "state"),
            XDG_RUNTIME_DIR=runtime,
            WAYLAND_DISPLAY=display,
        )
        env.pop("WAYLAND_DEBUG", None)
        if args.ime_protocol:
            from pywayland.client import Display
            import importlib

            bindings = output / "ime_protocol"
            subprocess.run(
                [
                    sys.executable,
                    "-m",
                    "pywayland.scanner",
                    "-o",
                    str(bindings),
                    "-i",
                    "/usr/share/wayland/wayland.xml",
                    "/usr/share/wayland-protocols/unstable/text-input/text-input-unstable-v3.xml",
                    str(args.ime_protocol.resolve()),
                ],
                check=True,
                stdout=stack.enter_context((output / "ime-bindings.log").open("wb")),
            )
            sys.path.insert(0, str(output))
            protocol = importlib.import_module("ime_protocol.input_method_unstable_v2")
            wayland = importlib.import_module("ime_protocol.wayland")
            ime_display = Display(env["WAYLAND_DISPLAY"])
            ime_display.connect()
            stack.callback(ime_display.disconnect)
            registry = ime_display.get_registry()
            globals = {}

            def global_added(registry, name, interface, version):
                if interface == "wl_seat":
                    globals["seat"] = registry.bind(
                        name, wayland.WlSeat, min(version, 7)
                    )
                elif interface == "zwp_input_method_manager_v2":
                    globals["manager"] = registry.bind(
                        name, protocol.ZwpInputMethodManagerV2, 1
                    )

            registry.dispatcher["global"] = global_added
            ime_display.roundtrip()
            input_method = globals["manager"].get_input_method(globals["seat"])
            ime_state = dict(serial=0, active=False)
            input_method.dispatcher["activate"] = lambda _: ime_state.update(
                active=True
            )
            input_method.dispatcher["deactivate"] = lambda _: ime_state.update(
                active=False
            )
            input_method.dispatcher["done"] = lambda _: ime_state.update(
                serial=ime_state["serial"] + 1
            )
            ime_display.roundtrip()

            def compose(preedit, commit=""):
                ime_display.roundtrip()
                assert ime_state["active"], ime_state
                input_method.set_preedit_string(
                    preedit, len(preedit.encode()), len(preedit.encode())
                )
                if commit:
                    input_method.commit_string(commit)
                input_method.commit(ime_state["serial"])
                ime_display.roundtrip()

            env["WAYLAND_DEBUG"] = "client"
        # Client discovery uses the private runtime directory. Drop desktop
        # control sockets as well; update() alone would retain absent keys.
        for name in (
            "DISPLAY",
            "NIRI_SOCKET",
            "SWAYSOCK",
            "I3SOCK",
            "ZCOMPSOCK",
            "STUDIO_TEST_COMPOSITOR_CONTROL",
        ):
            os.environ.pop(name, None)
        os.environ.update(env)
        driver = subprocess.Popen(
            [str(args.input_driver.resolve()), "HEADLESS-1", "1440", "1000"],
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
        )
        stack.callback(stop, driver)
        assert driver.stdout.readline().strip() == "ready"

        def send(*commands):
            for command in commands:
                driver.stdin.write(command + "\n")
                driver.stdin.flush()
                assert driver.stdout.readline().strip() == "ok"
                time.sleep(0.07)

        launches = 0

        def launch(reopen=False):
            nonlocal launches
            launches += 1
            log = stack.enter_context((output / f"studio-{launches}.log").open("wb"))
            cmd = [
                str(build / "simple-studio"),
                "--automation",
                "m51-design",
                "--verbose",
            ]
            if reopen:
                cmd += ["--workspace", str(workspace)]
            else:
                cmd += [
                    "--project",
                    str(project),
                    "--entry",
                    "Main.gui",
                    "--workspace",
                    str(workspace),
                ]
            if args.light:
                cmd.append("--light")
            process = subprocess.Popen(cmd, env=env, stdout=log, stderr=log)
            stack.callback(stop, process)
            client = connect("m51-design", devtools, process)
            stack.callback(client.close)
            (window,) = client.windows()
            window.layout_stable()
            return process, client, window

        process, client, window = launch()
        sys.path.insert(0, str(ROOT / "tools"))
        os.environ["STUDIO_BUILD"] = str(build)
        from authoring import parse

        def state():
            return parse({}, workbench=str(project), scope="", inspect=True)

        def control_id(name):
            return window.find_one(automation_id=name)

        def choose_command(opener, query):
            control_id(opener).invoke()
            field = until(
                lambda: window.find_all(
                    role="TextBox", name="Search commands", visible=True
                )
            )[0]
            write_text(window, field, query)
            field.key(257)

        def nodes(name):
            text = state()["documents"][name]["text"]
            return parse({name: text}, details=True)[name]["nodes"]

        def canvas_current():
            message = control_id("PreviewStatus").describe()["name"]
            return "预览已显示" in message or re.search(
                r"源码 v(\d+)\s+画面 v\1\s+已", message
            )

        def select_node(name):
            until(lambda: state().get("designer"))
            item = until(
                lambda: window.find_all(
                    role="ListItem", name__contains=name + " ·", visible=True
                )
            )[0]
            item.select()
            until(lambda: state().get("designer", {}).get("name") == name)

        def property_edit(name, value):
            until(canvas_current)
            page = state()["active"]
            before = state()["documents"][page]["revision"]
            write_text(window, control_id("AttributeSearch"), name)
            field = until(
                lambda: [
                    item
                    for item in window.find_all(
                        automation_id__contains="value.", visible=True, enabled=True
                    )
                    if item.info["automation_id"] == "value." + name
                    or ("." in name and item.info["automation_id"].endswith("." + name))
                ]
            )[0]
            write_text(window, field, value)
            field.key(257)
            until(lambda: state()["documents"][page]["revision"] > before)
            write_text(window, control_id("AttributeSearch"), "")
            until(canvas_current)

        def canvas_y():
            def measured():
                node = control_id("ProjectCanvas").describe()
                return node if node["has_layout"] and node["bounds"][2] > 0 else None

            return until(measured)["bounds"][1]

        def assert_path_layout():
            sample = window.snapshot()
            path = next(
                n
                for n in sample["nodes"]
                if n["automation_id"] == "CanvasSelectionPath"
            )
            status = next(
                n for n in sample["nodes"] if n["automation_id"] == "DesignStatus"
            )
            assert path["bounds"][3] >= 44, path
            assert path["bounds"][1] + path["bounds"][3] <= status["bounds"][1], (
                path,
                status,
            )

        def preview():
            with connect("m51-design-preview", devtools, process) as child:
                return child.windows()[0].snapshot()

        until(lambda: any(n["automation_id"] == "Heading" for n in preview()["nodes"]))
        assert "Main.gui" in state()["documents"]
        capture(window, output, "51-initial")
        assert_path_layout()
        # Select by source range through the actual editor; the canvas selection
        # and public property source must follow the same document.
        control_id("SplitView").invoke()
        source = control_id("source:Main.gui")
        heading = main.index("TextBlock Heading")
        source.set_text_selection(heading, heading)
        until(
            lambda: window.find_all(role="Text", name__contains="Heading · TextBlock")
        )
        search = control_id("AttributeSearch")
        write_text(window, search, "宽度")
        rows = until(
            lambda: [
                n["automation_id"]
                for n in window.snapshot()["nodes"]
                if n["visible"] and n["automation_id"].startswith("property-row.")
            ]
        )
        assert set(rows) == {
            "property-row.Width",
            "property-row.MinWidth",
            "property-row.MaxWidth",
        }, rows
        capture(window, output, "51-chinese-properties")
        write_text(window, search, "TextBlock.Width")
        until(lambda: control_id("property-row.Width").describe()["visible"])
        assert not window.find_all(automation_id="property-row.Text", visible=True)
        capture(window, output, "51-path-properties")
        write_text(window, search, "")
        control_id("CanvasView").invoke()
        window.layout_stable()
        if args.narrow:
            assert control(f"window pid={process.pid} resize 900 740")[0]["success"]
            until(lambda: window.snapshot()["nodes"][0]["bounds"][2] == 900)
            capture(window, output, "51-narrow-path")
            assert_path_layout()

        def point(name):
            worker = next(n for n in preview()["nodes"] if n["automation_id"] == name)
            canvas = control_id("ProjectCanvas").describe()["bounds"]
            rect = next(
                w["rect"]
                for w in control("get_windows")
                if w["pid"] == process.pid and w["mapped"]
            )
            box = worker["bounds"]
            clip = control_id("ProjectCanvas").describe()["clip"]
            left = max(canvas[0] + box[0], clip[0])
            top = max(canvas[1] + box[1], clip[1])
            right = min(canvas[0] + box[0] + box[2], clip[0] + clip[2])
            bottom = min(canvas[1] + box[1] + box[3], clip[1] + clip[3])
            assert left < right and top < bottom, (name, box, canvas, clip)
            return round(rect["x"] + (left + right) / 2), round(
                rect["y"] + (top + bottom) / 2
            )

        x, y = point("Heading")
        send(f"move {x} {y}", "down", "up", "down", "up")
        until(lambda: control_id("CanvasTextInput").describe()["visible"])
        text = control_id("CanvasTextInput")
        if args.ime_protocol:
            text.focus()
            compose("nihao")
            until(
                lambda: '.preedit_string("nihao"'
                in (output / "studio.log").read_text(errors="replace")
            )
            send("key 28")  # Native Enter during the active preedit.
            assert control_id("CanvasTextInput").describe()["visible"]
            assert state()["documents"]["Main.gui"]["text"] == main
            compose("", "你好")
            until(
                lambda: '.commit_string("你好")'
                in (output / "studio.log").read_text(errors="replace")
            )
            capture(window, output, "51-ime-editor")
            compose("ni")
            send("key 1")
            assert control_id("CanvasTextInput").describe()["visible"]
            assert state()["documents"]["Main.gui"]["text"] == main
            compose("")
        write_text(window, text, "取消这次修改")
        text.key(256)  # Escape leaves the source intact.
        until(lambda: not control_id("CanvasTextInput").describe()["visible"])
        assert state()["documents"]["Main.gui"]["text"] == main
        x, y = point("Heading")
        time.sleep(0.5)
        send(f"move {x} {y}", "down", "up", "down", "up")
        until(lambda: control_id("CanvasTextInput").describe()["visible"])
        text = control_id("CanvasTextInput")
        write_text(window, text, '新的"设置"')
        text.key(257, 1)  # Shift+Enter inserts a newline without submitting.
        text.text("第二行")
        assert state()["documents"]["Main.gui"]["text"] == main
        text.key(257)  # Enter.
        until(lambda: "新的" in state()["documents"]["Main.gui"]["text"])
        capture(window, output, "51-inline-submitted")
        control_id("Undo").invoke()
        until(lambda: state()["documents"]["Main.gui"]["text"] == main)
        control_id("Redo").invoke()
        until(lambda: "新的" in state()["documents"]["Main.gui"]["text"])
        control_id("Save").invoke()
        until(lambda: "新的" in (project / "Main.gui").read_text())
        capture(window, output, "51-saved")
        x, y = point("Upper")
        send(f"move {x} {y}", "right-down", "right-up")
        items = until(
            lambda: window.find_all(role="Button", name="选择重叠控件…", visible=True)
        )
        capture(window, output, "51-context-menu")
        items[0].invoke()
        lower = until(
            lambda: window.find_all(
                role="Button", name__contains="TextBlock Lower", visible=True
            )
        )
        capture(window, output, "51-overlap-menu")
        upper = window.find_one(
            role="Button", name__contains="TextBlock Upper", visible=True
        )
        upper.focus()
        send("key 108", "key 28")
        until(lambda: state().get("designer", {}).get("name") == "Lower")
        until(lambda: window.find_all(role="Text", name__contains="Lower · TextBlock"))
        assert_path_layout()
        select_node("Heading")
        original_main = state()["documents"]["Main.gui"]["text"]
        x, y = point("Heading")
        viewport = control_id("Artboard").describe()["bounds"]
        rect = next(
            w["rect"]
            for w in control("get_windows")
            if w["pid"] == process.pid and w["mapped"]
        )
        edge_y = round(rect["y"] + viewport[1] + viewport[3] - 4)
        original_y = canvas_y()
        send(f"move {x} {y}", "down", f"move {x + 8} {y + 6}", f"move {x + 8} {edge_y}")
        time.sleep(0.15)
        first_y = canvas_y()
        time.sleep(0.3)
        second_y = canvas_y()
        send("key 1", "up")
        assert second_y < first_y < original_y, (original_y, first_y, second_y)
        stopped_y = canvas_y()
        time.sleep(0.2)
        assert canvas_y() == stopped_y
        assert state()["documents"]["Main.gui"]["text"] == original_main
        capture(window, output, "51-edge-scroll-cancelled")
        control_id("ActualSize").invoke()
        until(lambda: canvas_y() == original_y)
        until(canvas_current)
        x, y = point("Heading")
        before_drop = state()["documents"]["Main.gui"]["revision"]
        send(f"move {x} {y}", "down", f"move {x+8} {y+6}", f"move {x+8} {edge_y}")
        time.sleep(0.4)
        send("up")
        until(lambda: state()["documents"]["Main.gui"]["revision"] > before_drop)
        until(canvas_current)
        moved = nodes("Main.gui")
        heading_node = next(n for n in moved if n["name"] == "Heading")
        assert heading_node["parent"] == next(
            n["id"] for n in moved if n["name"] == "Root"
        )
        position = next(
            p["value"]
            for p in heading_node["properties"]
            if p["name"] == "Canvas.Y" or p["name"].endswith(".Canvas.Y")
        )
        assert float(position) > 24, position
        released_y = canvas_y()
        time.sleep(0.2)
        assert canvas_y() == released_y
        control_id("Undo").invoke()
        until(lambda: state()["documents"]["Main.gui"]["text"] == original_main)
        until(canvas_current)
        choose_command("QuickFile", "Settings.gui")
        until(lambda: state().get("active") == "Settings.gui")
        control_id("CanvasView").invoke()
        until(
            lambda: any(
                n["automation_id"] == "SettingsRoot" for n in preview()["nodes"]
            )
        )
        history = [settings]
        for kind in ("TextBlock", "Panel", "Panel"):
            select_node("SettingsRoot")
            toolbox = control_id("Toolbox")
            write_text(window, toolbox, kind)
            choices = until(
                lambda: [
                    entry
                    for entry in window.find_all(
                        role="Button", name__contains=kind, visible=True
                    )
                    if entry.info["name"].split()[-1] == kind
                ]
            )
            choices[0].invoke()
            until(lambda: kind in control_id("Toolbox").describe()["value"])
            before = state()["documents"]["Settings.gui"]["revision"]
            control_id("InsertNode").invoke()
            until(lambda: state()["documents"]["Settings.gui"]["revision"] > before)
            history.append(state()["documents"]["Settings.gui"]["text"])
        created = nodes("Settings.gui")
        assert [n["type"] for n in created] == [
            "Canvas",
            "TextBlock",
            "Panel",
            "Panel",
        ], created
        control_id("AttributeCategory").expand()
        until(lambda: window.find_all(role="Button", name="全部", visible=True))[
            0
        ].invoke()
        for node, values in (
            (
                "TextBlock1",
                {
                    "Text": "设置",
                    "Width": "120",
                    "Height": "40",
                    "Canvas.X": "20",
                    "Canvas.Y": "20",
                },
            ),
            (
                "Panel1",
                {"Width": "120", "Height": "160", "Canvas.X": "20", "Canvas.Y": "100"},
            ),
            (
                "Panel2",
                {"Width": "120", "Height": "160", "Canvas.X": "180", "Canvas.Y": "100"},
            ),
        ):
            select_node(node)
            for name, value in values.items():
                property_edit(name, value)
                history.append(state()["documents"]["Settings.gui"]["text"])
        capture(window, output, "51-built-from-blank")
        until(canvas_current)

        alignment_source = state()["documents"]["Settings.gui"]["text"]
        select_node("TextBlock1")
        send("keydown 29")
        for name in ("Panel1", "Panel2"):
            x, y = point(name)
            send(f"move {x} {y}", "down", "up")
        send("keyup 29")
        until(lambda: len(state().get("designer", {}).get("selected", [])) == 3)
        choose_command("QuickCommand", "选区属性操作")
        field = until(
            lambda: window.find_all(
                role="TextBox", name="Search commands", visible=True
            )
        )[0]
        write_text(window, field, "左对齐")
        capture(window, output, "51-align-options")
        assert window.find_all(
            role="Button", name__contains="左对齐", visible=True
        ), "alignment command is missing"
        field.key(257)
        until(lambda: state()["documents"]["Settings.gui"]["text"] != alignment_source)
        until(canvas_current)
        aligned = nodes("Settings.gui")
        positions = [
            next(
                p["value"]
                for p in n["properties"]
                if p["name"] == "Canvas.X" or p["name"].endswith(".Canvas.X")
            )
            for n in aligned
            if n["name"] in ("TextBlock1", "Panel1", "Panel2")
        ]
        assert [float(x) for x in positions] == [180, 180, 180], positions
        capture(window, output, "51-multiselect-aligned")
        control_id("Undo").invoke()
        until(lambda: state()["documents"]["Settings.gui"]["text"] == alignment_source)
        until(canvas_current)

        def drag_node(name, target, copy=False):
            until(canvas_current)
            before = state()["documents"]["Settings.gui"]["revision"]
            x, y = point(name)
            tx, ty = point(target)
            if copy:
                send("keydown 29")
            send(
                f"move {x} {y}",
                "down",
                f"move {x + 8} {y + 6}",
                f"move {tx} {ty}",
                "up",
            )
            if copy:
                send("keyup 29")
            until(lambda: state()["documents"]["Settings.gui"]["revision"] > before)
            until(canvas_current)
            history.append(state()["documents"]["Settings.gui"]["text"])

        drag_node("TextBlock1", "Panel1")
        drag_node("TextBlock1", "Panel2")
        tree = nodes("Settings.gui")
        title = next(n for n in tree if n["name"] == "TextBlock1")
        assert title["parent"] == next(
            n["id"] for n in tree if n["name"] == "Panel2"
        ), tree
        drag_node("TextBlock1", "Panel1", True)
        assert sum(n["type"] == "TextBlock" for n in nodes("Settings.gui")) == 2
        capture(window, output, "51-cross-container-copy")
        for expected in reversed(history[:-1]):
            control_id("Undo").invoke()
            until(lambda: state()["documents"]["Settings.gui"]["text"] == expected)
            until(canvas_current)
        assert (
            nodes("Settings.gui")
            == parse({"Settings.gui": settings}, details=True)["Settings.gui"]["nodes"]
        )
        for expected in history[1:]:
            control_id("Redo").invoke()
            until(lambda: state()["documents"]["Settings.gui"]["text"] == expected)
            until(canvas_current)
        control_id("Save").invoke()
        until(lambda: (project / "Settings.gui").read_text() == history[-1])
        control_id("ZoomOut").invoke()

        def canvas_offset():
            window.layout_stable()
            canvas = control_id("ProjectCanvas").describe()
            area = control_id("Artboard").describe()
            assert canvas["has_layout"] and area["has_layout"], (canvas, area)
            return [canvas["bounds"][i] - area["bounds"][i] for i in (0, 1)]

        settings_offset = canvas_offset()
        settings_zoom = control_id("ScaleLabel").describe()["name"]
        assert settings_zoom != "100%", settings_zoom
        choose_command("QuickFile", "Other.gui")
        until(lambda: state().get("active") == "Other.gui")
        control_id("CanvasView").invoke()
        until(
            lambda: any(n["automation_id"] == "OtherLabel" for n in preview()["nodes"])
        )
        until(canvas_current)
        control_id("ActualSize").invoke()
        window.layout_stable()
        capture(window, output, "51-before-expression")
        x, y = point("OtherLabel")
        send(f"move {x} {y}", "down", "up", "down", "up")
        until(
            lambda: state().get("selection", {}).get("text")
            == 'trn("Other", "Others", 1)'
        )
        assert (
            state()["documents"]["Other.gui"]["text"]
            == (project / "Other.gui").read_text()
        )
        assert not control_id("CanvasTextInput").describe()["visible"]
        assert control_id("source:Other.gui").describe()["visible"]
        capture(window, output, "51-expression-source")
        control_id("SplitView").invoke()
        other_selection = state()["selection"]
        choose_command("QuickFile", "Main.gui")
        until(lambda: state().get("active") == "Main.gui")
        control_id("CanvasView").invoke()
        select_node("Heading")
        control_id("AttributeCategory").expand()
        until(lambda: window.find_all(role="Button", name="常用", visible=True))[
            0
        ].invoke()
        write_text(window, control_id("AttributeSearch"), "Width")
        until(lambda: control_id("value.Width").describe()["visible"])
        choose_command("QuickCommand", "选区属性操作")
        field = until(
            lambda: window.find_all(
                role="TextBox", name="Search commands", visible=True
            )
        )[0]
        write_text(window, field, "收藏属性")
        field.key(257)
        until(lambda: "已更新收藏" in control_id("Status").describe()["name"])
        write_text(window, control_id("AttributeSearch"), "")

        def rows():
            return [
                n
                for n in window.snapshot()["nodes"]
                if n["visible"]
                and n["has_layout"]
                and n["automation_id"].startswith("property-row.")
            ]

        until(lambda: rows() and rows()[0]["automation_id"] == "property-row.Width")
        category = until(
            lambda: window.find_all(
                role="Button", name__contains="▾   常用", visible=True
            )
        )[0]
        category.invoke()
        until(lambda: not control_id("value.Width").describe()["visible"])
        write_text(window, control_id("AttributeSearch"), "TextBlock.Width")
        until(lambda: control_id("value.Width").describe()["visible"])
        write_text(window, control_id("AttributeSearch"), "")
        until(lambda: not control_id("value.Width").describe()["visible"])
        capture(window, output, "51-favorite-collapsed")
        category = until(
            lambda: window.find_all(
                role="Button", name__contains="▸   常用", visible=True
            )
        )[0]
        category.invoke()
        write_text(window, control_id("AttributeSearch"), "TextBlock.Text")
        value = until(
            lambda: window.find_all(automation_id="value.Text", visible=True)
        )[0]
        until(lambda: "第二行" in value.describe()["value"])
        write_text(window, control_id("AttributeSearch"), "")
        for mode in ("代码", "调试", "设计", "调试", "代码", "设计"):
            choose_command("QuickCommand", mode + "布局")
            until(
                lambda: control_id("Artboard").describe()["visible"] == (mode == "设计")
                and control_id("source:Main.gui").describe()["visible"]
                == (mode != "调试")
            )
            window.layout_stable()
            assert control_id("source:Main.gui").describe()["visible"] == (
                mode != "调试"
            )
            assert control_id("Artboard").describe()["visible"] == (mode == "设计")
            if mode == "设计":
                category = control_id("AttributeCategory").describe()
                assert category["clip"][2] >= category["bounds"][2] - 1, category
                search = control_id("AttributeSearch").describe()
                assert search["visible"] and search["bounds"][2] > 0
                assert search["clip"][2] >= search["bounds"][2] - 1, search
            capture(window, output, "51-layout-" + mode)
        # Active tab is changed without switching away before closing.
        control_id("CodeView").invoke()
        control_id("source:Main.gui").focus()
        send("keydown 29", "key 16", "keyup 29")  # Ctrl+Q checkpoints workspace.
        until(lambda: process.poll() is not None)
        data = json.loads(workspace.read_text())
        assert (
            data["version"] == 2 and data["views"]["Main.gui"]["mode"] == "code"
        ), data
        client.close()
        process, client, window = launch(True)
        until(lambda: control_id("source:Main.gui").describe()["visible"])
        assert not control_id("Artboard").describe()["visible"]
        capture(window, output, "51-restored-code")
        assert "Width" in data["favorite_properties"], data
        assert data["views"]["Other.gui"]["mode"] == "split", data["views"]
        assert data["views"]["Settings.gui"]["canvas_zoom"] != 1, data["views"]
        assert (
            data["views"]["Settings.gui"]["canvas_x"],
            data["views"]["Settings.gui"]["canvas_y"],
        ) != (0, 0), data["views"]
        choose_command("QuickFile", "Other.gui")
        until(lambda: state().get("active") == "Other.gui")
        assert state()["selection"] == other_selection, (state(), other_selection)
        assert control_id("source:Other.gui").describe()["visible"]
        assert control_id("Artboard").describe()["visible"]
        choose_command("QuickFile", "Settings.gui")
        until(lambda: state().get("active") == "Settings.gui")
        until(canvas_current)
        assert state()["documents"]["Settings.gui"]["text"] == history[-1]
        assert control_id("ScaleLabel").describe()["name"] == settings_zoom
        restored_offset = canvas_offset()
        assert all(abs(a - b) < 1 for a, b in zip(restored_offset, settings_offset)), (
            restored_offset,
            settings_offset,
        )
        assert not control_id("source:Settings.gui").describe()["visible"]
        assert control_id("Artboard").describe()["visible"]
        assert (
            sum(n["automation_id"].startswith("TextBlock") for n in preview()["nodes"])
            == 2
        )
        capture(window, output, "51-restored-settings")
        choose_command("QuickFile", "Main.gui")
        until(lambda: state().get("active") == "Main.gui")
        control_id("source:Main.gui").focus()
        send("keydown 29", "key 16", "keyup 29")
        until(lambda: process.poll() is not None)
        client.close()
        # Removing a non-imported page must not hide other recovery notices.
        (project / "Settings.gui").rename(project / "Settings.gui.saved")
        other = project / "Other.gui"
        changed_other = "// Changed while Studio was closed.\n" + other.read_text()
        other.write_text(changed_other)
        process, client, window = launch(True)
        until(lambda: state().get("active") == "Main.gui")
        until(lambda: control_id("source:Main.gui").describe()["visible"])
        notice = until(
            lambda: (message := control_id("RecoveryNotice").describe()["value"])
            and "已跳过无法恢复的文档：Settings.gui" in message
            and "Other.gui：文档已变更，仅恢复视图" in message
            and message
        )
        window.layout_stable()
        notice_state = control_id("RecoveryNotice").describe()
        assert notice_state["value"] == notice
        assert notice_state["visible"] and notice_state["has_layout"]
        assert "Settings.gui" not in state()["documents"]
        capture(window, output, "51-missing-document-notice")
        choose_command("QuickFile", "Other.gui")
        until(lambda: state().get("active") == "Other.gui")
        assert control_id("source:Other.gui").describe()["visible"]
        assert control_id("Artboard").describe()["visible"]
        assert state()["selection"] != other_selection
        assert state()["documents"]["Other.gui"]["text"] == changed_other
        assert other.read_text() == changed_other
        capture(window, output, "51-changed-document-view")
        window.find_one(
            root=control_id("RecoveryNotice"), role="Button", name="关闭", visible=True
        ).invoke()
        until(lambda: not control_id("RecoveryNotice").describe()["visible"])
        assert state()["documents"]["Other.gui"]["text"] == changed_other
        assert control_id("source:Other.gui").describe()["visible"]
        assert control_id("Artboard").describe()["visible"]
        print(
            "PASS: M51 native Chinese properties, paths, inline text, undo/redo, "
            "save, active-tab view restoration, missing and changed documents"
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compositor", type=Path, required=True)
    parser.add_argument("--controller", type=Path, required=True)
    parser.add_argument("--input-driver", type=Path, required=True)
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--narrow", action="store_true")
    parser.add_argument(
        "--ime-protocol",
        type=Path,
        help="input-method-unstable-v2.xml for a private protocol input-method fixture",
    )
    exercise(parser.parse_args())
