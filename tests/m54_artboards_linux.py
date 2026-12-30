"""M54 scene artboards on a private Wayland compositor."""

import argparse
from contextlib import ExitStack, contextmanager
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
    (project / "Data.gui").write_text(
        'import "Part.gui"; component Data { Panel DataRoot { Part {} TextBlock Translated { Width: 128; Text: resource("translated"); Wrap: false; } TextBlock DataName { Text: model.name; } repeat item in model.items key item.key { TextBlock Item { Text: item.title; } } } }'
    )
    (project / "Part.gui").write_text(
        'component Part { TextBlock SharedLabel { Text: "Shared source"; } }'
    )
    (project / "Data.preview.json").write_text(
        json.dumps(
            {
                "sample": {"items": []},
                "languages": {
                    "en": {"translated": "Short"},
                    "zh-CN": {
                        "translated": "这是一段用于检查场景语言切换后固定宽度裁切的中文长译文"
                    },
                },
            }
        )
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

            # Keep private IME traffic out of routine acceptance logs.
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
        with (output / "render-core.log").open("wb") as core_log:
            subprocess.run(
                [
                    str(build / "studio-artboard-tests"),
                    str(project),
                    str(build / "simple-studio-preview"),
                    str(output / "core-gpu"),
                    "gpu",
                ],
                env=env,
                check=True,
                stdout=core_log,
                stderr=core_log,
            )
            subprocess.run(
                [
                    str(build / "studio-artboard-tests"),
                    str(project),
                    str(build / "simple-studio-preview"),
                    str(output / "core-software"),
                    "software",
                ],
                env=env,
                check=True,
                stdout=core_log,
                stderr=core_log,
            )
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
            "m54-boards",
            "--verbose",
        ]
        if args.light:
            command.append("--light")
        process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
        stack.callback(stop, process)
        client = connect("m54-boards", devtools, process)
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

        @contextmanager
        def diagnostics():
            try:
                yield
            except Exception:
                try:
                    capture(window, output, "54-last-failure")
                    (output / "last-failure.json").write_text(
                        json.dumps(window.snapshot(), ensure_ascii=False)
                    )
                except Exception:
                    pass
                raise

        stack.enter_context(diagnostics())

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

        def open_boards():
            item("CanvasView").invoke()
            until(current)
            send("keydown 29", "keydown 56", "key 31", "keyup 56", "keyup 29")
            until(lambda: window.find_all(automation_id="Artboards", visible=True))
            wait_boards()

        def wait_boards():
            until(
                lambda: "当前批次" in item("ArtboardState0").describe()["name"]
                and "当前批次" in item("ArtboardState1").describe()["name"],
                timeout=50,
            )

        def close_boards():
            send("key 1")
            until(lambda: not window.find_all(automation_id="Artboards", visible=True))

        def retire_workers():
            for path in (output / "state/simple-studio/preview").glob("*.jsonl"):
                events = [json.loads(line) for line in path.read_text().splitlines()]
                started = [
                    event["pid"] for event in events if event.get("event") == "started"
                ]
                for pid in started[-1:]:
                    try:
                        # Only the logged child of this isolated test instance.
                        if (
                            Path(f"/proc/{pid}/exe").resolve()
                            == build / "simple-studio-preview"
                        ):
                            os.kill(pid, signal.SIGTERM)
                    except (ProcessLookupError, FileNotFoundError):
                        pass

        stack.callback(retire_workers)
        until(current)
        if args.narrow:
            assert control(f"window pid={process.pid} resize 900 760")[0]["success"]
            window.layout_stable()
        send("keydown 29", "keydown 56", "key 31", "keyup 56", "keyup 29")
        until(lambda: window.find_all(automation_id="Artboards", visible=True))
        try:
            until(
                lambda: "当前批次" in item("ArtboardState0").describe()["name"],
                timeout=50,
            )
        except TimeoutError:
            capture(window, output, "54-failure")
            (output / "failure.json").write_text(
                json.dumps(window.snapshot(), ensure_ascii=False)
            )
            raise
        until(
            lambda: "当前批次" in item("ArtboardState1").describe()["name"], timeout=50
        )
        assert "失败" not in item("ArtboardState0").describe()["name"]
        capture(window, output, "54-initial-pair")
        item("SetArtboardBaseline").invoke()
        until(lambda: "0像素变化" in item("ArtboardComparison0").describe()["name"])
        capture(window, output, "54-baseline")
        # Activate the measured fixed-column warning and check exact source token.
        issue_list = item("ArtboardIssues0")
        issue_list.scroll_into_view()
        row = until(
            lambda: window.find_all(
                role="ListItem", name__contains="文字宽", visible=True
            )
        )[0]
        row.select()
        issue_list.focus()
        issue_list.key(257)
        until(lambda: not window.find_all(automation_id="Artboards", visible=True))
        assert state().get("selection", {}).get("text") == "ColumnSpec", state().get(
            "selection"
        )
        source = item("source:Main.gui")
        edited = main.replace('ColumnSpec: "96,*"', 'ColumnSpec: "480,*"')
        write_text(window, source, edited)
        until(lambda: state()["documents"]["Main.gui"]["text"] == edited)
        assert (project / "Main.gui").read_text() == main
        open_boards()
        until(
            lambda: "同条件基线" in item("ArtboardComparison1").describe()["name"]
            and "0像素变化" not in item("ArtboardComparison1").describe()["name"]
        )
        capture(window, output, "54-draft-baseline-changed")
        close_boards()
        item("CodeView").invoke()
        source = item("source:Main.gui")
        source.focus()
        source.key(90, 2)
        until(lambda: state()["documents"]["Main.gui"]["text"] == main)
        open_boards()
        until(lambda: "0像素变化" in item("ArtboardComparison1").describe()["name"])
        capture(window, output, "54-undo-restores-baseline")
        # Invalid -> identical valid profile must automatically recover.
        profile = project / "Main.preview.json"
        original_profile = profile.read_text()
        profile.write_text("{")
        until(lambda: "配置无效" in item("ArtboardStatus").describe()["name"])
        assert not item("SetArtboardBaseline").describe()["enabled"]
        profile.write_text(original_profile)
        wait_boards()
        capture(window, output, "54-profile-recovered")
        item("ConfigureArtboards").invoke()
        until(lambda: window.find_all(automation_id="ArtboardSettings", visible=True))
        if args.ime_protocol:
            item("ArtboardName").focus()
            until(lambda: item("ArtboardName").describe()["text_input_ready"])
            until(lambda: (ime_display.roundtrip(), ime_state["active"])[1])
            compose("场景")
            assert window.find_all(automation_id="ArtboardSettings", visible=True)
            compose("", "场景")
        write_text(window, item("ArtboardName"), "验收窄窗")
        write_text(window, item("ArtboardLanguage"), "zh-CN")
        item("ArtboardScale").expand()
        try:
            until(lambda: window.find_all(role="Button", name="2", visible=True))[
                0
            ].invoke()
        except TimeoutError:
            capture(window, output, "54-settings-failure")
            (output / "settings-failure.json").write_text(
                json.dumps(window.snapshot(), ensure_ascii=False)
            )
            raise
        write_text(
            window, item("ArtboardSample"), json.dumps({"name": "long", "items": []})
        )
        capture(window, output, "54-native-settings")
        until(lambda: window.find_all(role="Button", name="应用场景", visible=True))[
            0
        ].invoke()
        until(
            lambda: not window.find_all(automation_id="ArtboardSettings", visible=True)
        )
        until(
            lambda: "当前批次" in item("ArtboardState0").describe()["name"]
            and "模拟比例 2" in item("ArtboardTitle0").describe()["name"],
            timeout=50,
        )
        until(lambda: "条件变化" in item("ArtboardComparison0").describe()["name"])
        capture(window, output, "54-configured-pair")
        # A semantically invalid model is isolated from the second board.
        item("ConfigureArtboards").invoke()
        until(lambda: window.find_all(automation_id="ArtboardSettings", visible=True))
        write_text(window, item("ArtboardSample"), '{"count":"invalid"}')
        until(lambda: window.find_all(role="Button", name="应用场景", visible=True))[
            0
        ].invoke()
        until(lambda: "失败" in item("ArtboardState0").describe()["name"], timeout=50)
        assert "当前批次" in item("ArtboardState1").describe()["name"]
        assert "上一成功帧" in item("ArtboardSelection0").describe()["name"]
        assert "Empty image" not in item("ArtboardImage0").describe()["value"]
        assert not item("SetArtboardBaseline").describe()["enabled"]
        capture(window, output, "54-one-scene-failed-old-frame")
        item("ConfigureArtboards").invoke()
        until(lambda: window.find_all(automation_id="ArtboardSettings", visible=True))
        write_text(window, item("ArtboardSample"), '{"items":[]}')
        until(lambda: window.find_all(role="Button", name="应用场景", visible=True))[
            0
        ].invoke()
        wait_boards()
        before_refresh = item("ArtboardState0").describe()["name"]
        item("RefreshArtboard0").invoke()
        until(lambda: item("ArtboardState0").describe()["name"] != before_refresh)
        wait_boards()
        item("AddArtboard").invoke()
        until(
            lambda: "当前批次" in item("ArtboardState2").describe()["name"], timeout=50
        )
        capture(window, output, "54-three-scenes")
        item("EditArtboard2").invoke()
        until(lambda: window.find_all(automation_id="ArtboardSettings", visible=True))
        until(lambda: window.find_all(role="Button", name="应用场景", visible=True))[
            0
        ].invoke()
        wait_boards()
        item("RemoveArtboard").invoke()
        until(lambda: not item("ArtboardTitle2").describe()["visible"])
        send("key 1")
        until(lambda: not window.find_all(automation_id="Artboards", visible=True))
        until(
            lambda: (output / "session.workspace").exists()
            and len(
                json.loads((output / "session.workspace").read_text()).get(
                    "artboards", []
                )
            )
            == 2
        )
        saved_scenes = json.loads((output / "session.workspace").read_text())[
            "artboards"
        ]
        assert saved_scenes[0]["scale"] == 2 and saved_scenes[0]["name"] == "验收窄窗"
        retire_workers()
        client.close()
        stop(process)
        reopen = [
            str(build / "simple-studio"),
            "--workspace",
            str(output / "session.workspace"),
            "--automation",
            "m54-boards",
        ]
        if args.light:
            reopen.append("--light")
        process = subprocess.Popen(reopen, env=env, stdout=log, stderr=log)
        stack.callback(stop, process)
        client = connect("m54-boards", devtools, process)
        stack.callback(client.close)
        (window,) = client.windows()
        until(current)
        open_boards()
        assert "模拟比例 2" in item("ArtboardTitle0").describe()["name"]
        assert "验收窄窗" in item("ArtboardTitle0").describe()["name"]
        assert "未设置基线" in item("ArtboardComparison0").describe()["name"]
        capture(window, output, "54-workspace-reopened")
        item("RefreshArtboards").invoke()
        close_boards()
        time.sleep(0.5)
        assert (project / "Main.gui").read_text() == main
        print(
            "PASS: frozen GPU/software scenes, source property navigation, unsaved draft baseline/undo, profile recovery, failed-scene old frame, per-board refresh, native settings, IME, workspace reopen and cancel",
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
