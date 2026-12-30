"""M53 real layout evidence/editing on a private Wayland compositor."""

import argparse
from contextlib import ExitStack
import json
import os
import re
import signal
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from edit_run_automation import capture, connect, write_text
from m55_review_linux import until, stop

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "libsimple/tests/platform_tests"))
from private_wayland_display import headless_display


def exercise(args):
    build, output = args.build.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    import shutil

    for name in ("project", "state", "session.workspace"):
        previous = output / name
        if previous.is_dir():
            shutil.rmtree(previous)
        elif previous.exists():
            previous.unlink()
    project = output / "project"
    project.mkdir(exist_ok=True)
    main = """component Main {
 Grid Root { Width: 700; Height: 360; ColumnSpec: "96,*"; RowSpec: "60,*"; Padding: "8 10"; Gap: 4;
  Button Narrow { Grid.Column: 0; Grid.Row: 0; Padding: "8 4 8 4"; Margin: "1 2"; Text: "A very long button caption 中文布局"; Wrap: false; }
  TextBlock Other { Grid.Column: 1; Grid.Row: 0; Text: "右侧内容"; }
  TextBox Input { Grid.Column: 1; Grid.Row: 1; Text: ""; }
  ScrollView Scroller { Grid.Column: 0; Grid.Row: 1; Width: 96; Height: 260; HorizontalScrollBarVisibility: "Disabled";
   Canvas ScrollContent { Width: 80; Height: 700;
    TextBlock Reachable { Canvas.Y: 400; Width: 70; Height: 24; Text: "可滚动到"; }
    TextBlock Partial { Canvas.Y: 100; Width: 70; Height: 300; Text: "部分"; }
   }
   TextBlock Outside { Margin: "200 0 0 0"; Width: 70; Height: 24; Text: "范围外"; }
  }
 }
}"""
    (project / "Main.gui").write_text(main)
    (project / "Main.preview.json").write_text(
        json.dumps({"width": 760, "height": 600})
    )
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
                renderer="gles2",
            )
        )
        display = str(Path(env["XDG_RUNTIME_DIR"]) / env["WAYLAND_DISPLAY"])
        env.update(
            XDG_RUNTIME_DIR=stack.enter_context(
                tempfile.TemporaryDirectory(prefix="s-")
            ),
            WAYLAND_DISPLAY=display,
            XDG_STATE_HOME=str(output / "state"),
        )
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
            "WAYLAND_DISPLAY",
            "WAYLAND_SOCKET",
            "NIRI_SOCKET",
            "SWAYSOCK",
            "I3SOCK",
            "ZCOMPSOCK",
            "STUDIO_TEST_COMPOSITOR_CONTROL",
        ):
            os.environ.pop(name, None)
        os.environ.update(env)
        log = stack.enter_context((output / "studio.log").open("wb"))
        command = [
            str(build / "simple-studio"),
            "--project",
            str(project),
            "--entry",
            "Main.gui",
            "--workspace",
            str(output / "session.workspace"),
            "--automation",
            "m53-layout",
            "--verbose",
        ]
        if args.light:
            command.append("--light")
        process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
        stack.callback(stop, process)
        client = connect("m53-layout", devtools, process)
        stack.callback(client.close)
        (window,) = client.windows()
        window.layout_stable()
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
                time.sleep(0.08)

        sys.path.insert(0, str(ROOT / "tools"))
        os.environ["STUDIO_BUILD"] = str(build)
        from authoring import parse

        def state():
            return parse({}, workbench=str(project), scope="", inspect=True)

        def item(name):
            return window.find_one(automation_id=name)

        def current():
            message = item("PreviewStatus").describe()["name"]
            return "预览已显示" in message or re.search(
                r"源码 v(\d+)\s+画面 v\1\s+已", message
            )

        def select(name):
            until(current)
            row = until(
                lambda: window.find_all(
                    role="ListItem", name__contains=name + " ·", visible=True
                )
            )[0]
            row.select()
            until(lambda: state().get("designer", {}).get("name") == name)

        def open_inspector():
            # Native keyboard shortcut on the explicit private output.
            send("keydown 29", "keydown 56", "key 18", "keyup 56", "keyup 29")
            until(
                lambda: window.find_all(automation_id="LayoutInspector", visible=True)
            )
            until(lambda: "帧" in item("LayoutBoxSummary").describe()["name"])
            (output / "inspector.json").write_text(
                json.dumps(window.snapshot(), ensure_ascii=False)
            )
            capture(window, output, "53-inspector-current")

        def close_inspector():
            send("key 1")
            until(
                lambda: not window.find_all(
                    automation_id="LayoutInspector", visible=True
                )
            )

        def evidence():
            return item("LayoutConstraintEvidence").describe()["value"]

        def issues():
            snapshot = window.snapshot()
            root = item("LayoutIssues").info["node"]
            return [
                n["name"]
                for n in snapshot["nodes"]
                if n.get("parent") == root and n["role"] == "ListItem"
            ]

        def caption_warning():
            return any(
                "文字宽" in n["name"]
                for n in window.snapshot()["nodes"]
                if n["visible"]
            )

        until(current)
        if args.narrow:
            assert control(f"window pid={process.pid} resize 900 760")[0]["success"]
            window.layout_stable()
        select("Narrow")
        open_inspector()
        until(caption_warning)
        assert "Grid列 0：实宽 96.0" in evidence(), evidence()
        assert "ColumnSpec" in evidence(), evidence()
        all_issues = [
            n["name"] for n in window.snapshot()["nodes"] if n["role"] == "ListItem"
        ]
        assert any("Reachable" in x and "可滚动到" in x for x in all_issues), all_issues
        assert any("Partial" in x and "部分显示" in x for x in all_issues), all_issues
        assert any("Outside" in x and "无交集" in x for x in all_issues), all_issues
        assert item("ApplyLayoutBox").describe()["enabled"]
        assert not item("ApplyLayoutGap").describe()["enabled"]
        x, y, w, h = item("LayoutBoxProperty").describe()["bounds"]
        rect = next(
            w["rect"]
            for w in control("get_windows")
            if w["pid"] == process.pid and w["mapped"]
        )
        send(f"move {round(rect['x']+x+w-20)} {round(rect['y']+y+h/2)}", "down", "up")
        capture(window, output, "53-themed-combobox")
        (output / "combo.json").write_text(
            json.dumps(window.snapshot(), ensure_ascii=False)
        )
        until(lambda: window.find_all(role="Button", name="Margin", visible=True))
        capture(window, output, "53-themed-combobox")
        send("key 1")
        capture(window, output, "53-fixed-track-cause")
        before = state()["documents"]["Main.gui"]["text"]
        if args.ime_protocol:
            item("BoxEdge0").focus()
            until(lambda: (ime_display.roundtrip(), ime_state["active"])[1])
            compose("一")
            until(lambda: not item("ApplyLayoutBox").describe()["enabled"])
            assert state()["documents"]["Main.gui"]["text"] == before
            compose("")
            until(lambda: item("ApplyLayoutBox").describe()["enabled"])

        write_text(window, item("BoxEdge0"), "12")
        item("ApplyLayoutBox").invoke()
        until(lambda: state()["documents"]["Main.gui"]["text"] != before)
        assert 'Padding: "12 4 8 4"' in state()["documents"]["Main.gui"]["text"]
        assert "Gap: 4;" in state()["documents"]["Main.gui"]["text"]
        close_inspector()
        send("keydown 29", "key 44", "keyup 29")
        until(lambda: state()["documents"]["Main.gui"]["text"] == before)
        until(current)
        select("Narrow")
        open_inspector()
        # Invalid numbers cannot create a draft or history.
        write_text(window, item("BoxEdge0"), "-1")
        item("ApplyLayoutBox").invoke()
        until(lambda: "有限非负" in item("LayoutEditStatus").describe()["name"])
        assert state()["documents"]["Main.gui"]["text"] == before
        capture(window, output, "53-invalid-edge")
        close_inspector()
        # Follow the actual constraint declaration from the narrow Button report.
        select("Narrow")
        open_inspector()
        item("LayoutInspectorBody").set_scroll(0, 400)
        until(lambda: item("LayoutConstraintSources").describe()["visible"])
        item("LayoutConstraintSources").scroll_to(3)
        target = until(
            lambda: window.find_all(
                role="ListItem", name__contains="Root · ColumnSpec", visible=True
            )
        )
        target[0].select()
        item("LayoutConstraintSources").focus()
        item("LayoutConstraintSources").key(257)
        source = until(
            lambda: window.find_all(automation_id="source:Main.gui", visible=True)
        )[0]
        assert state().get("selection", {}).get("text") == "ColumnSpec", state().get(
            "selection"
        )
        capture(window, output, "53-constraint-source")
        updated = main.replace('ColumnSpec: "96,*"', 'ColumnSpec: "480,*"')
        write_text(window, source, updated)
        until(lambda: state()["documents"]["Main.gui"]["text"] == updated)
        item("CanvasView").invoke()
        until(current)
        select("Narrow")
        open_inspector()
        until(lambda: "Grid列 0：实宽 480.0" in evidence())
        assert not caption_warning(), issues()
        capture(window, output, "53-track-fixed")
        close_inspector()
        send("keydown 29", "key 44", "keyup 29")
        until(lambda: state()["documents"]["Main.gui"]["text"] == main)
        until(current)
        select("Narrow")
        open_inspector()
        until(caption_warning)
        capture(window, output, "53-track-undo")
        close_inspector()
        until(current)
        select("Narrow")
        open_inspector()
        write_text(window, item("BoxEdge2"), "14")
        item("ApplyLayoutBox").invoke()
        until(lambda: 'Padding: "8 4 14 4"' in state()["documents"]["Main.gui"]["text"])
        close_inspector()
        until(current)
        send("keydown 29", "key 31", "keyup 29")
        until(lambda: not state()["documents"]["Main.gui"]["dirty"])
        assert 'Padding: "8 4 14 4"' in (project / "Main.gui").read_text()
        # Stop only this test's logged worker before terminating the owner.
        records = list((output / "state/simple-studio/preview").glob("*.jsonl"))
        workers = [
            json.loads(line)["pid"]
            for path in records
            for line in path.read_text().splitlines()
            if json.loads(line).get("event") == "started"
        ]
        if workers:
            try:
                os.kill(workers[-1], signal.SIGTERM)
            except ProcessLookupError:
                pass
        client.close()
        stop(process)
        reopen = [
            str(build / "simple-studio"),
            "--workspace",
            str(output / "session.workspace"),
            "--automation",
            "m53-layout",
            "--verbose",
        ]
        if args.light:
            reopen.append("--light")
        process = subprocess.Popen(reopen, env=env, stdout=log, stderr=log)
        stack.callback(stop, process)
        client = connect("m53-layout", devtools, process)
        stack.callback(client.close)
        (window,) = client.windows()
        until(current)
        select("Narrow")
        open_inspector()
        assert item("BoxEdge2").describe()["value"] == "14"
        capture(window, output, "53-saved-reopened")
        print(
            "PASS: native GPU fixed-track cause, local LTRB editing, invalid input, source navigation, track fix and undo",
            flush=True,
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compositor", type=Path, required=True)
    parser.add_argument("--controller", type=Path, required=True)
    parser.add_argument("--input-driver", type=Path, required=True)
    parser.add_argument("--ime-protocol", type=Path)
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--narrow", action="store_true")
    exercise(parser.parse_args())
