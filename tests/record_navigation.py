"""Drive the recorder, then replay its exported Python file in fresh target processes."""

from contextlib import contextmanager
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from layout_baseline import launch, wait_for
from x11_matrix import parse_args


def exercise(args, directory):
    output = directory / "settings.py"
    env = dict(
        os.environ,
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for name in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(name, None)

    @contextmanager
    def fixture(mode=""):
        with tempfile.TemporaryDirectory(dir=directory) as runtime:
            env["XDG_RUNTIME_DIR"] = runtime
            log = Path(runtime) / "target.log"
            with launch([args.fixture] + ([mode] if mode else []), log, env) as target:
                wait_for(target, lambda: "ready" in log.read_text(), log)
                yield target, log

    def xdo(*commands):
        return subprocess.check_output(
            ["xdotool", *map(str, commands)], text=True
        ).strip()

    def shot(name):
        if args.output:
            args.output.mkdir(parents=True, exist_ok=True)
            time.sleep(0.25)
            subprocess.run(
                ["import", "-window", window, args.output / (name + ".png")], check=True
            )

    def expect(message):
        wait_for(ui, lambda: message in log.read_text(), log)

    def key(name):
        xdo("key", "--delay", 90, name)

    def click(x, y):
        xdo("mousemove", "--window", window, x * args.scale, y * args.scale, "click", 1)

    def ready(index):
        expect(f"steps={index} 选择目标")
        # Input goes to the newly presented controls, including on scaled X11 displays.
        time.sleep(0.18)

    def record(file):
        return [args.studio, "-a", "studio.record.fixture", "--record", file, "-v"] + (
            ["--light"] if args.light else []
        )

    log = directory / "studio.log"
    with fixture() as (target, events), launch(record(output), log, env) as ui:
        ready(0)
        window = xdo(
            "search", "--onlyvisible", "--name", "^Simple Studio$"
        ).splitlines()[0]
        xdo("windowraise", window, "windowfocus", window)
        shot("start")
        click(90, 562)
        ready(1)
        key("F7")
        expect("steps=2 已记录  等待可见  ·  Repeat")
        key("F6")
        ready(3)
        click(140, 214)
        expect("选中  Done")
        key("F6")
        ready(4)
        key("F6")
        ready(5)
        key("F8")
        expect("steps=6 已记录  断言已开  ·  Repeat")
        assert not output.exists()
        shot("steps")
        key("alt+Down")
        key("alt+Down")
        expect("选中  Gain")
        key("alt+v")
        key("ctrl+a")
        xdo("type", "--delay", 60, "108")
        key("F6")
        expect("请输入范围内")
        key("ctrl+a")
        xdo("type", "--delay", 60, "43")
        key("F6")
        ready(7)
        key("F8")
        expect("steps=8 已记录  断言数值  ·  Gain")
        shot("range")
        xdo("windowsize", window, 960 * args.scale, 660 * args.scale)
        shot("minimum")
        key("ctrl+s")
        expect("steps=8 已导出")
        assert events.read_text().splitlines()[-4:] == [
            "open repeat=0",
            "toggle=1",
            "closed repeat=1",
            "open repeat=1",
        ]
        shot("export")
        key("ctrl+q")
        assert ui.wait(timeout=5) == 0

    original = output.read_text()
    assert (
        '("set_range_value", "Gain", "43")' in original
        and '("assert_range", "Gain", "45")' in original
    )
    assert '("assert_toggle", "Repeat", "checked")' in original
    assert (
        subprocess.run(
            record(output), env=env, capture_output=True, timeout=5
        ).returncode
        == 2
    )
    assert output.read_text() == original

    def replay(file, mode="", failure=None):
        with fixture(mode) as (target, events):
            run = subprocess.run(
                [
                    sys.executable,
                    "-B",
                    file,
                    "--devtools",
                    env["STUDIO_DEVTOOLS"],
                    "--timeout",
                    "1.5",
                ],
                env=env,
                timeout=12,
                text=True,
                capture_output=True,
            )
            if failure:
                assert run.returncode != 0 and failure in run.stderr, (
                    run,
                    events.read_text(),
                )
            else:
                assert run.returncode == 0 and "passed 8 steps" in run.stdout, (
                    run,
                    events.read_text(),
                )
            actions = events.read_text()
            if mode == "--ambiguous":
                assert "open repeat" not in actions
            elif mode == "--lost-reply":
                assert actions.count("open repeat") == 1 and "step 2" not in run.stdout
            else:
                assert actions.count("toggle=") == 1 and actions.endswith(
                    "open repeat=1\n"
                ), actions

    replay(output)
    replay(output, "--no-edit", "step 7 failed: set_range_value Gain")
    replay(output, "--locked", "read-only range")
    bad_range = directory / "bad-range.py"
    bad_range.write_text(original.replace('"Gain", "45"', '"Gain", "43"'))
    replay(bad_range, failure="step 8 failed: assert_range Gain 43")
    wrong = directory / "incorrect.py"
    wrong.write_text(original.replace('"Repeat", "checked"', '"Repeat", "unchecked"'))
    replay(wrong, failure="step 6 failed: assert_toggle Repeat unchecked")
    replay(output, "--ambiguous", "step 1 failed: invoke Settings")
    replay(output, "--lost-reply", "step 1 failed: invoke Settings")

    denied = directory / "denied.py"
    with fixture("--no-edit") as (target, events), launch(
        record(denied), log, env
    ) as ui:
        ready(0)
        window = xdo(
            "search", "--onlyvisible", "--name", "^Simple Studio$"
        ).splitlines()[0]
        xdo("windowraise", window, "windowfocus", window)
        key("F6")
        ready(1)
        key("alt+Down")
        key("alt+Down")
        expect("选中  Gain")
        key("F6")
        expect("steps=1 已停止 · 目标未授权")
        key("ctrl+s")
        key("ctrl+q")
        assert ui.wait(timeout=5) == 0 and not denied.exists()

    for mode, error in [
        ("--ambiguous", "控件标识重复"),
        ("--readonly", "未授权"),
        ("--lost-reply", "未确认动作结果"),
        ("", "已断开"),
    ]:
        rejected = directory / "rejected.py"
        with fixture(mode) as (target, events), launch(
            record(rejected), log, env
        ) as ui:
            ready(0)
            window = xdo(
                "search", "--onlyvisible", "--name", "^Simple Studio$"
            ).splitlines()[0]
            xdo("windowraise", window, "windowfocus", window)
            if not mode:
                target.terminate()
                target.wait(timeout=5)
                key("F5")
            else:
                key("F6")
            expect(error)
            if mode == "--lost-reply":
                shot("lost-reply")
            key("F6")
            key("ctrl+s")
            assert not rejected.exists()
            assert events.read_text().count("open repeat") == int(
                mode == "--lost-reply"
            )
            assert "steps=1" not in log.read_text()
            key("ctrl+q")
            assert ui.wait(timeout=5) == 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(parse_args(), Path(directory))
