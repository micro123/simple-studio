"""M52 preview reliability acceptance on an isolated Linux Wayland desktop."""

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
    raise TimeoutError("Expected M52 state")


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
 Canvas Root { Width: 800; Height: 1200; Background: resource("paper");
  ToggleButton Interactive { Canvas.X: 24; Canvas.Y: 24; Width: 160; Height: 40; Text: "Try"; }
  TextBox Input { Canvas.X: 24; Canvas.Y: 84; Width: 240; Height: 40; Text: ""; }
  TextBlock Heading { Canvas.X: 24; Canvas.Y: 144; Width: 220; Height: 48; Text: "设置"; }
  TextBlock Lower { Canvas.X: 24; Canvas.Y: 300; Width: 220; Height: 48; Text: "下层"; }
  TextBlock Upper { Canvas.X: 24; Canvas.Y: 300; Width: 220; Height: 48; Text: "上层"; }
  Panel Group { Canvas.X: 300; Canvas.Y: 300; Width: 220; Height: 240; }
 }
}"""
    (project / "Main.gui").write_text(main)
    preview_config = project / "Main.preview.json"
    preview_config.write_text(
        json.dumps({"width": 760, "height": 600, "resources": {"paper": "#e7f2ef"}})
    )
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

        author_build = build
        if args.handshake:
            import shutil

            fault_root = Path(
                stack.enter_context(tempfile.TemporaryDirectory(prefix="m52-fault-"))
            )
            marker = fault_root / "worker.pid"
            fault_build = fault_root / "binaries"
            fault_build.mkdir(exist_ok=True)
            shutil.copy2(build / "simple-studio", fault_build / "simple-studio")
            (fault_build / "ui").symlink_to(build / "ui", target_is_directory=True)
            wrapper = fault_build / "simple-studio-preview"
            wrapper.write_text(
                "#!/usr/bin/env python3\n"
                + "import ctypes, os, signal, subprocess, sys\nfrom pathlib import Path\n"
                + "def parent_death(): ctypes.CDLL(None).prctl(1, signal.SIGKILL)\n"
                + "child = subprocess.Popen(["
                + repr(str(build / "simple-studio-preview"))
                + ", *sys.argv[1:]], stdout=subprocess.PIPE, text=True, preexec_fn=parent_death)\n"
                + "for line in child.stdout:\n"
                + " if line.startswith('TEXTURE '):\n"
                + "  os.kill(child.pid, signal.SIGSTOP)\n"
                + "  Path("
                + repr(str(marker))
                + ").write_text(str(child.pid))\n"
                + " print(line, end='', flush=True)\n"
            )
            wrapper.chmod(0o755)

            build = fault_build
        launches = 0

        def launch(reopen=False):
            nonlocal launches
            launches += 1
            log = stack.enter_context((output / f"studio-{launches}.log").open("wb"))
            cmd = [
                str(build / "simple-studio"),
                "--automation",
                "m52-preview",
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
            client = connect("m52-preview", devtools, process)
            stack.callback(client.close)
            (window,) = client.windows()
            window.layout_stable()
            return process, client, window

        previous_logs = set((output / "state/simple-studio/preview").glob("*.jsonl"))
        process, client, window = launch()
        sys.path.insert(0, str(ROOT / "tools"))
        os.environ["STUDIO_BUILD"] = str(author_build)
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

        def preview():
            with connect("m52-preview-preview", devtools, process) as child:
                return child.windows()[0].snapshot()

        if args.handshake:
            control_id("SplitView").invoke()
            until(lambda: control_id("source:Main.gui").describe()["visible"])
            source = control_id("source:Main.gui")
            until(marker.exists)
            fault_pid = int(marker.read_text())

            # Bind cleanup to this live process identity; a reused integer PID is never signalled.
            pidfd = os.pidfd_open(fault_pid)
            stack.callback(os.close, pidfd)

            def retire_fault():
                try:
                    signal.pidfd_send_signal(pidfd, signal.SIGCONT)
                    signal.pidfd_send_signal(pidfd, signal.SIGKILL)
                except ProcessLookupError:
                    pass

            stack.callback(retire_fault)
            changed = main.replace("设置", "握手停滞时编辑")
            started = time.monotonic()
            write_text(window, source, changed)
            assert state()["documents"]["Main.gui"]["text"] == changed
            elapsed = time.monotonic() - started
            assert elapsed < 1.0, elapsed
            until(
                lambda: "GPU 画布传输失败"
                in control_id("PreviewStatus").describe()["value"]
            )
            assert state()["documents"]["Main.gui"]["text"] == changed
            capture(window, output, "52-handshake-failed-editable")
            logs = (
                set((output / "state/simple-studio/preview").glob("*.jsonl"))
                - previous_logs
            )
            events = [
                json.loads(line)
                for path in logs
                for line in path.read_text().splitlines()
            ]
            stopped = [e for e in events if e["event"] == "stopped"]
            assert (
                len(stopped) == 1 and "I/O timed out" in stopped[0]["reason"]
            ), stopped
            print(
                "PASS: GPU handshake stalled; owner editing remained responsive",
                elapsed,
                flush=True,
            )
            return

        until(canvas_current)
        if args.narrow:
            assert control(f"window pid={process.pid} resize 900 740")[0]["success"]
            window.layout_stable()
        control_id("SplitView").invoke()
        until(lambda: control_id("source:Main.gui").describe()["visible"])
        until(canvas_current)

        def diagnostics(label=None):
            control_id("PreviewDiagnosticsButton").invoke()
            summary = control_id("PreviewDiagnosticsSummary").describe()["value"]
            if label:
                capture(window, output, label)
            root = control_id("PreviewDiagnostics")
            window.find_one(
                root=root, role="Button", name="关闭", visible=True
            ).invoke()
            return summary

        def measures(text):
            counts = re.search(r"命令发送：(\d+)  已处理：(\d+)  等待：(\d+)", text)
            assert counts, text
            return tuple(map(int, counts.groups()))

        def caught_up():
            text = diagnostics()
            sent, processed, waiting = measures(text)
            return text if sent == processed and waiting == 0 else None

        def byte_counts(summary):
            values = re.search(
                r"命令写／读：(\d+) / (\d+) B  语义读：(\d+) B  源码写：(\d+) B",
                summary,
            )
            assert values, summary
            return dict(
                zip(
                    ("command_write", "command_read", "semantic_read", "source_write"),
                    map(int, values.groups()),
                )
            )

        scenarios = {}

        def record_scenario(name, started, baseline, elapsed=None):
            end = until(caught_up)
            scenarios[name] = dict(
                elapsed_ms=(
                    (time.monotonic() - started) * 1000 if elapsed is None else elapsed
                ),
                bytes={
                    key: value - byte_counts(baseline)[key]
                    for key, value in byte_counts(end).items()
                },
                before=baseline,
                after=end,
            )
            (output / "52-scenarios.json").write_text(
                json.dumps(scenarios, ensure_ascii=False, indent=2)
            )

        before = until(caught_up)
        time.sleep(6)
        static = diagnostics("52-static-diagnostics")
        assert "静态／已就绪" in static and "命令等待处理" not in static, static
        assert measures(static)[2] == 0, static
        assert "源码／已发送／已显示：1 / 1 / 1" in static, static
        bytes_before = int(re.search(r"语义读：(\d+) B", static)[1])
        time.sleep(1)
        stable = diagnostics()
        assert int(re.search(r"语义读：(\d+) B", stable)[1]) == bytes_before, (
            static,
            stable,
        )

        def worker_pid():
            log = (output / "studio-1.log").read_text(errors="replace")
            return int(re.findall(r"preview_pid=(\d+)", log)[-1])

        def point(name, worker=None):
            sample = worker.snapshot() if worker else preview()
            node = next(n for n in sample["nodes"] if n["automation_id"] == name)
            host = control_id("ProjectCanvas").describe()["bounds"]
            rect = next(
                w["rect"]
                for w in control("get_windows")
                if w["pid"] == process.pid and w["mapped"]
            )
            box = node["bounds"]
            return round(rect["x"] + host[0] + box[0] + box[2] / 2), round(
                rect["y"] + host[1] + box[1] + box[3] / 2
            )

        control_id("Preview").invoke()
        until(lambda: "运行模式" in control_id("PreviewStatus").describe()["value"])
        with connect("m52-preview-preview", devtools, process) as child:
            worker = child.windows()[0]
            worker.trace_start()
            x, y = point("Interactive", worker)
            send(f"move {x} {y}", "down", "up")
            until(
                lambda: worker.find_one(automation_id="Interactive").describe()["value"]
                == "true"
            )
            x, y = point("Input", worker)
            send(f"move {x} {y}", "down", "up", "key 30")
            until(
                lambda: worker.find_one(automation_id="Input").describe()["value"]
                == "a"
            )
            if args.ime_protocol:
                compose("ni")
                compose("", "你好")
                until(
                    lambda: worker.find_one(automation_id="Input").describe()["value"]
                    == "a你好"
                )
                compose("cancel")
                compose("")
                send("key 1")
            trace = worker.trace_stop()
            (output / "52-input-trace.json").write_text(
                json.dumps(trace, ensure_ascii=False)
            )
            assert not trace["dropped"], trace
            targets = {
                worker.find_one(automation_id=n).info["node"]
                for n in ("Interactive", "Input")
            }
            events = [
                r
                for r in trace["records"]
                if r["receiver"] in targets and r["target"] == r["receiver"]
            ]
            kinds = [r["kind"] for r in events]
            assert kinds.count(3) == kinds.count(4) == 2, kinds
            assert (
                kinds.index(3) < kinds.index(4) < kinds.index(6) < kinds.index(7)
            ), kinds
            if args.ime_protocol:
                assert 8 in kinds and kinds.index(8) < kinds.index(
                    7, kinds.index(8)
                ), kinds
            assert len({r["sequence"] for r in events}) == len(events)
        control_id("EditSession").invoke()
        until(lambda: "编辑模式" in control_id("PreviewStatus").describe()["value"])
        select_node("Heading")
        baseline = until(caught_up)
        revision = state()["documents"]["Main.gui"]["revision"]
        x, y = point("Heading")
        started = time.monotonic()
        send(f"move {x} {y}", "down")
        for step in range(1, 31):
            send(f"move {x + step * 2} {y + step}")
            time.sleep(0.006)
        send("up")
        until(lambda: state()["documents"]["Main.gui"]["revision"] > revision)
        until(canvas_current)
        elapsed = (time.monotonic() - started) * 1000
        record_scenario("continuous_drag", started, baseline, elapsed)
        # Measure actual property-grid commits, including runtime validation and source-to-frame updates.
        baseline = until(caught_up)
        property_times = []
        started = time.monotonic()
        for value in ("224", "228", "220"):
            revision = state()["documents"]["Main.gui"]["revision"]
            write_text(window, control_id("AttributeSearch"), "Width")
            field = until(
                lambda: window.find_all(
                    automation_id="value.Width", visible=True, enabled=True
                )
            )[0]
            operation = time.monotonic()
            write_text(window, field, value)
            field.key(257)
            until(lambda: state()["documents"]["Main.gui"]["revision"] > revision)
            until(canvas_current)
            property_times.append((time.monotonic() - operation) * 1000)
        record_scenario("property_edits", started, baseline)
        scenarios["property_edits"]["operation_ms"] = property_times
        write_text(window, control_id("AttributeSearch"), "")
        write_text(window, control_id("source:Main.gui"), main)
        until(canvas_current)
        # Real-source changes must replace the displayed token only after a texture and mapping arrive.
        source = control_id("source:Main.gui")
        text = main
        for index in range(6):
            text = main.replace('Text: "设置"', f'Text: "修改{index}"')
            write_text(window, source, text)
        until(canvas_current)
        assert state()["documents"]["Main.gui"]["text"] == text
        capture(window, output, "52-updated-canvas")
        capture(window, output, "52-valid-before-error")
        valid_texture = control_id("ProjectCanvas").describe()
        write_text(window, source, text + "\ncomponent Broken {")
        until(lambda: state()["documents"]["Main.gui"]["text"].endswith("Broken {"))
        time.sleep(0.6)
        assert control_id("ProjectCanvas").describe()["visible"]
        capture(window, output, "52-syntax-retained")
        retained = diagnostics()
        assert "保留" in retained and "输入连接：false" in retained, retained
        # Compare an interior blank patch in the known window renderer, outside focus/selection overlays.
        from PIL import Image

        host = valid_texture["bounds"]
        patch = (
            round(host[0] + 250),
            round(host[1] + 180),
            round(host[0] + 285),
            round(host[1] + 210),
        )
        before_pixels = Image.open(output / "52-valid-before-error.png").crop(patch)
        after_pixels = Image.open(output / "52-syntax-retained.png").crop(patch)
        assert (
            before_pixels.tobytes() == after_pixels.tobytes()
        ), "retained canvas patch changed"
        write_text(window, source, text)
        until(canvas_current)
        # Freeze only this test worker. Queue native input while Studio stays responsive.
        pid = worker_pid()
        x, y = point("Heading")
        os.kill(pid, signal.SIGSTOP)
        stack.callback(
            lambda: (
                os.kill(pid, signal.SIGCONT) if Path(f"/proc/{pid}").exists() else None
            )
        )
        send(f"move {x} {y}")
        for index in range(360):
            driver.stdin.write(f"move {x + index % 12} {y + index % 5}\n")
            driver.stdin.flush()
            assert driver.stdout.readline().strip() == "ok"
            time.sleep(0.006)
        time.sleep(1.1)
        stalled = diagnostics("52-stalled-diagnostics")
        assert "命令等待处理" in stalled and measures(stalled)[2] >= 100, stalled
        changed = text.replace("修改5", "停滞时编辑")
        write_text(window, source, changed)
        assert state()["documents"]["Main.gui"]["text"] == changed
        os.kill(pid, signal.SIGCONT)
        until(canvas_current)
        after = until(caught_up)
        batch = re.search(r"处理批次：(\d+)  峰值批量：(\d+)", after)
        stalled_batches = int(re.search(r"处理批次：(\d+)", stalled)[1])
        assert (
            batch and int(batch[1]) - stalled_batches >= 2 and 0 < int(batch[2]) <= 64
        ), after
        assert measures(after)[1] - measures(stalled)[1] >= 100, (stalled, after)
        (output / "52-measurements.json").write_text(
            json.dumps(
                dict(static=static, stalled=stalled, recovered=after),
                ensure_ascii=False,
                indent=2,
            )
        )
        # Kill this test process and require an explicit restart, retaining unsaved source.
        control_id("ZoomOut").invoke()
        window.layout_stable()
        zoom = control_id("ScaleLabel").describe()["value"]
        select_node("Heading")
        select_node("Root")
        window.find_one(role="List", name="控件树", visible=True).focus()
        window.find_one(role="List", name="控件树", visible=True).key(263)
        until(
            lambda: not window.find_all(
                role="ListItem", name__contains="Heading ·", visible=True
            )
        )
        selection = state()["selection"]

        def canvas_offset():
            host = control_id("ProjectCanvas").describe()["bounds"]
            area = control_id("Artboard").describe()["bounds"]
            return host[0] - area[0], host[1] - area[1]

        offset = canvas_offset()
        os.kill(pid, signal.SIGKILL)
        until(lambda: "异常退出" in control_id("PreviewStatus").describe()["value"])
        time.sleep(0.5)
        assert state()["documents"]["Main.gui"]["text"] == changed
        control_id("PreviewDiagnosticsButton").invoke()
        capture(window, output, "52-exit-diagnostics")
        control_id("RestartPreview").invoke()
        until(canvas_current)
        assert worker_pid() != pid
        assert state()["documents"]["Main.gui"]["text"] == changed
        assert state()["selection"] == selection
        assert control_id("ScaleLabel").describe()["value"] == zoom
        assert all(abs(a - b) < 1 for a, b in zip(canvas_offset(), offset)), (
            canvas_offset(),
            offset,
        )
        assert not window.find_all(
            role="ListItem", name__contains="Heading ·", visible=True
        )
        window.find_one(role="List", name="控件树", visible=True).focus()
        window.find_one(role="List", name="控件树", visible=True).key(262)
        until(
            lambda: window.find_all(
                role="ListItem", name__contains="Heading ·", visible=True
            )
        )
        capture(window, output, "52-restarted-draft")
        for index in range(6):
            page = "Other.gui" if index % 2 == 0 else "Main.gui"
            started = time.monotonic()
            choose_command("QuickFile", page)
            until(lambda: state().get("active") == page)
            until(canvas_current)

            def page_matches():
                try:
                    sample = preview()
                    expected = "OtherLabel" if page == "Other.gui" else "Interactive"
                    return any(n["automation_id"] == expected for n in sample["nodes"])
                except (ConnectionError, RuntimeError, OSError):
                    return False

            until(page_matches)
            assert state()["active"] == page
            elapsed = (time.monotonic() - started) * 1000
            # Switching pages starts a new worker session, so its counters begin at zero.
            summary = until(caught_up)
            scenarios[f"page_{index + 1}"] = dict(
                page=page, elapsed_ms=elapsed, bytes=byte_counts(summary), after=summary
            )
            (output / "52-scenarios.json").write_text(
                json.dumps(scenarios, ensure_ascii=False, indent=2)
            )
        assert state()["documents"]["Main.gui"]["text"] == changed
        # Resource-only hot updates keep source digests unchanged; texture and semantic tokens must both advance.
        previous_version = int(
            re.search(r"源码／已发送／已显示：(\d+)", diagnostics())[1]
        )
        preview_config.write_text(
            json.dumps({"width": 760, "height": 600, "resources": {"paper": "#f2e7df"}})
        )
        until(
            lambda: int(re.search(r"源码／已发送／已显示：(\d+)", diagnostics())[1])
            > previous_version
        )
        until(canvas_current)
        assert state()["documents"]["Main.gui"]["text"] == changed
        # A launch-profile change is explicit, rather than a mode-switch that leaves input disconnected forever.
        preview_config.write_text(
            json.dumps({"width": 840, "height": 620, "resources": {"paper": "#f2e7df"}})
        )
        until(lambda: "需要手动重启" in control_id("PreviewStatus").describe()["value"])
        control_id("PreviewDiagnosticsButton").invoke()
        control_id("RestartPreview").invoke()
        until(canvas_current)
        window.layout_stable()
        assert abs(control_id("ProjectCanvas").describe()["bounds"][2] - 840 * 0.8) < 1
        assert state()["documents"]["Main.gui"]["text"] == changed
        diagnostics("52-final-diagnostics")
        if args.overload:
            x, y = point("Heading")
            overloaded_pid = worker_pid()
            os.kill(overloaded_pid, signal.SIGSTOP)
            try:
                send(f"move {x} {y}")
                for index in range(6000):
                    driver.stdin.write(f"move {x + index % 12} {y + index % 5}\n")
                    driver.stdin.flush()
                    assert driver.stdout.readline().strip() == "ok"
                    time.sleep(0.001)
                    if (
                        index % 250 == 0
                        and "过载" in control_id("PreviewStatus").describe()["value"]
                    ):
                        break
                until(
                    lambda: "预览命令过载"
                    in control_id("PreviewStatus").describe()["value"]
                )
                assert state()["documents"]["Main.gui"]["text"] == changed
                capture(window, output, "52-command-overload")
            finally:
                if Path(f"/proc/{overloaded_pid}").exists():
                    os.kill(overloaded_pid, signal.SIGCONT)
        print(
            "PASS: M52 static, ordered input, source tokens, retained errors, worker stall/exit and explicit restart",
            flush=True,
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compositor", type=Path, required=True)
    parser.add_argument("--controller", type=Path, required=True)
    parser.add_argument("--input-driver", type=Path, required=True)
    parser.add_argument("--handshake", action="store_true")
    parser.add_argument("--overload", action="store_true")
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--narrow", action="store_true")
    parser.add_argument("--ime-protocol", type=Path)
    exercise(parser.parse_args())
