"""Run shared GPU canvas acceptance on a private Wayland compositor or its Xwayland server."""

import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import subprocess as sp
import sys
import time


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(5)
        except sp.TimeoutExpired:
            process.kill()
            process.wait()


def wait(read, process, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        assert process.poll() is None, process.returncode
        value = read()
        if value:
            return value
        time.sleep(0.05)
    raise TimeoutError("Private GPU display did not become ready")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("libsimple", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--x11", action="store_true")
    parser.add_argument("--native-input", action="store_true")
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--language", choices=("lua", "python"), default="lua")
    parser.add_argument("--compositor", type=Path, required=True)
    parser.add_argument("--controller", type=Path, required=True)
    parser.add_argument("--input-driver", type=Path, required=True)
    parser.add_argument("--devtools", type=Path)
    args = parser.parse_args()
    source = args.libsimple.resolve()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    args.devtools = (
        args.devtools.resolve()
        if args.devtools
        else args.studio.resolve().parent
        / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools"
    )
    sys.path.insert(0, str(source / "tests/platform_tests"))
    sys.path.insert(0, str(source / "tools/automation"))
    from edit_run_automation import exercise

    if args.compositor:
        from private_wayland_display import headless_display

        with headless_display(
            args.compositor, args.controller, args.output, 1500, 1000, renderer="gles2"
        ) as (env, request):
            os.environ.pop("LIBGL_ALWAYS_SOFTWARE", None)
            env["STUDIO_TEST_COMPOSITOR_CONTROL"] = str(args.controller.resolve())
            env["XMODIFIERS"] = "@im=none"
            keyboard = None
            if args.input_driver:
                output = next(o for o in request("get_outputs") if o["active"])
                keyboard = sp.Popen(
                    [str(args.input_driver.resolve()), output["name"], "1500", "1000"],
                    env=env,
                    stdin=sp.PIPE,
                    stdout=sp.PIPE,
                    stderr=sp.DEVNULL,
                    text=True,
                )
                assert keyboard.stdout.readline().strip() == "ready"
            with ExitStack() as input_stack:
                if keyboard:
                    input_stack.callback(stop, keyboard)
                run_headless(args, env, exercise, keyboard, request)
        return


def run_headless(args, env, exercise, keyboard, request):
    def initialize(pid, workbench):
        if keyboard:
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                windows = [w for w in request("get_windows") if w["mapped"]]
                window = next(
                    (w for w in windows if w["pid"] == pid),
                    windows[0] if args.x11 and len(windows) == 1 else None,
                )
                if window:
                    rect = window["rect"]
                    print(
                        f"move {rect['x']+400} {rect['y']+200}",
                        file=keyboard.stdin,
                        flush=True,
                    )
                    assert keyboard.stdout.readline().strip() == "ok"
                    for command in ("down", "up"):
                        print(command, file=keyboard.stdin, flush=True)
                        assert keyboard.stdout.readline().strip() == "ok"
                    time.sleep(0.1)
                    from native_gui_automation import Element

                    original_click = Element.click

                    def physical_click(element):
                        if element.window.client is not workbench.client:
                            return original_click(element)
                        x, y, width, height = element.describe()["bounds"]
                        for command in (
                            f"move {round(rect['x']+x+width/2)} {round(rect['y']+y+height/2)}",
                            "down",
                            "up",
                        ):
                            print(command, file=keyboard.stdin, flush=True)
                            assert keyboard.stdout.readline().strip() == "ok"
                        time.sleep(0.08)

                    Element.click = physical_click

                    def native_keyboard(command, *params):
                        letters = dict(
                            zip(
                                "qwertyuiopasdfghjklzxcvbnm",
                                (
                                    16,
                                    17,
                                    18,
                                    19,
                                    20,
                                    21,
                                    22,
                                    23,
                                    24,
                                    25,
                                    30,
                                    31,
                                    32,
                                    33,
                                    34,
                                    35,
                                    36,
                                    37,
                                    38,
                                    44,
                                    45,
                                    46,
                                    47,
                                    48,
                                    49,
                                    50,
                                ),
                            )
                        )
                        keys = {
                            **letters,
                            "space": 57,
                            "Escape": 1,
                            "F6": 64,
                            "Return": 28,
                        }
                        mods = {"ctrl": 29, "shift": 42, "alt": 56, "super": 125}

                        def send(text):
                            print(text, file=keyboard.stdin, flush=True)
                            assert keyboard.stdout.readline().strip() == "ok"

                        if command == "mousemove":
                            x, y = int(params[2]), int(params[3])
                            send(f"move {rect['x']+x} {rect['y']+y}")
                            if "click" in params:
                                send("down")
                                send("up")
                        elif command == "key":
                            parts = params[-1].split("+")
                            for mod in parts[:-1]:
                                send(f"keydown {mods[mod]}")
                            send(f"key {keys[parts[-1]]}")
                            for mod in reversed(parts[:-1]):
                                send(f"keyup {mods[mod]}")
                        else:
                            for char in str(params[-1]):
                                shifted = char.isupper()
                                if shifted:
                                    send("keydown 42")
                                key = letters.get(
                                    char.lower(), {" ": 57, ".": 52, "-": 12}.get(char)
                                )
                                if char.isdigit():
                                    key = 11 if char == "0" else int(char) + 1
                                if key is None:
                                    raise ValueError(
                                        "Unsupported private keyboard character"
                                    )
                                send(f"key {key}")
                                if shifted:
                                    send("keyup 42")
                                time.sleep(0.02)
                        time.sleep(0.08)

                    return native_keyboard
                time.sleep(0.05)
            raise TimeoutError("Private input could not enter Studio")

    if args.x11:
        number = next(
            n
            for n in range(210, 500)
            if not Path(f"/tmp/.X11-unix/X{n}").exists()
            and not Path(f"/tmp/.X{n}-lock").exists()
        )
        log = (args.output / "xwayland.log").open("w")
        satellite = sp.Popen(
            ["xwayland-satellite", f":{number}"], env=env, stdout=log, stderr=log
        )
        try:
            wait(lambda: Path(f"/tmp/.X11-unix/X{number}").exists(), satellite)
            env.update(
                DISPLAY=f":{number}",
                LIBSIMPLE_PLATFORM_BACKEND="x11",
                XDG_SESSION_TYPE="x11",
            )
            os.environ.clear()
            os.environ.update(env)
            exercise(
                args.studio.resolve(),
                args.devtools,
                args.output,
                args.light,
                args.language,
                args.native_input,
                initialize,
            )
        finally:
            stop(satellite)
            log.close()
    else:
        os.environ.clear()
        os.environ.update(env)
        exercise(
            args.studio.resolve(),
            args.devtools,
            args.output,
            args.light,
            args.language,
            args.native_input,
            initialize,
        )


if __name__ == "__main__":
    main()
