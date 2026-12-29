"""Exercise the actual CEF assistant, Dock moves and owner shutdown on private X11."""

import argparse
import json
import select
from contextlib import ExitStack
import os
from pathlib import Path
import signal
import sys
import subprocess as sp
import tempfile
import time


def wait(predicate, label, timeout=25):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            value = predicate()
        except Exception:
            value = None
        if value:
            return value
        time.sleep(0.1)
    raise TimeoutError(label)


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(5)
        except sp.TimeoutExpired:
            process.kill()
            process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("libsimple", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--wayland", action="store_true")
    parser.add_argument("--ime", action="store_true")
    parser.add_argument("--images", action="store_true")
    parser.add_argument("--input-driver", type=Path)
    parser.add_argument("--compositor", type=Path)
    parser.add_argument("--controller", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with ExitStack() as stack:
        private = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        log = stack.enter_context((args.output / "assistant-dock.log").open("w"))
        bus = sp.Popen(
            [
                "dbus-daemon",
                "--nofork",
                "--print-address=1",
                f"--config-file={args.libsimple / 'tests/native_gui/fixtures/isolated-bus.conf'}",
            ],
            stdout=sp.PIPE,
            stderr=log,
            text=True,
        )
        stack.callback(stop, bus)
        address = bus.stdout.readline().strip()
        env = dict(
            os.environ,
            DBUS_SESSION_BUS_ADDRESS=address,
            AT_SPI_BUS_ADDRESS=address,
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            XDG_SESSION_TYPE="x11",
            XDG_CONFIG_HOME=str(private / "config"),
            XDG_STATE_HOME=str(private / "state"),
            XDG_CACHE_HOME=str(private / "cache"),
            STUDIO_CEF_DISABLE_SANDBOX="1",
            GSETTINGS_BACKEND="memory",
            GIO_USE_VFS="local",
            STUDIO_AGENT_CONFIG="",
            OPENAI_API_KEY="",
            LC_ALL="C.UTF-8",
            XMODIFIERS="@im=none",
            GTK_IM_MODULE="",
            QT_IM_MODULE="",
        )
        if args.ime:
            assert not args.wayland, "This fixture exercises X11 XIM"
            env.update(
                HOME=str(private),
                XDG_DATA_HOME=str(private / "data"),
                XDG_RUNTIME_DIR=str(private),
            )
            sys.path.insert(0, str(args.libsimple.resolve() / "tests/native_gui"))
            from input_method_fixture import start_rime, activate_rime

            start_rime(stack, env, private / "config", log)
        env.pop("NO_AT_BRIDGE", None)
        if args.wayland and args.compositor:
            sys.path.insert(0, str(args.libsimple.resolve() / "tests/platform_tests"))
            from private_wayland_display import headless_display

            display_env, display_request = stack.enter_context(
                headless_display(
                    args.compositor,
                    args.controller,
                    args.output,
                    2000,
                    1400,
                    1.5,
                    renderer="gles2",
                )
            )
            env.update(
                {
                    k: v
                    for k, v in display_env.items()
                    if k
                    in (
                        "WAYLAND_DISPLAY",
                        "XDG_RUNTIME_DIR",
                        "ZCOMPSOCK",
                        "WLR_BACKENDS",
                        "WLR_RENDERER",
                        "WLR_RENDERER_ALLOW_SOFTWARE",
                    )
                }
            )
            env.pop("LIBGL_ALWAYS_SOFTWARE", None)
            env.pop("DISPLAY", None)
            env.update(LIBSIMPLE_PLATFORM_BACKEND="wayland", XDG_SESSION_TYPE="wayland")
            output = next(o for o in display_request("get_outputs") if o["active"])
            driver = sp.Popen(
                [
                    str(args.input_driver.resolve()),
                    output["name"],
                    str(round(output["rect"]["width"] / output["scale"])),
                    str(round(output["rect"]["height"] / output["scale"])),
                ],
                env=env,
                stdin=sp.PIPE,
                stdout=sp.PIPE,
                stderr=log,
                text=True,
            )
            stack.callback(stop, driver)
            assert (
                select.select([driver.stdout], [], [], 8)[0]
                and driver.stdout.readline().strip() == "ready"
            )

            def send(command):
                print(command, file=driver.stdin, flush=True)
                assert (
                    select.select([driver.stdout], [], [], 6)[0]
                    and driver.stdout.readline().strip() == "ok"
                )
                time.sleep(0.04)

            def hosted_window():
                return next(
                    (
                        w
                        for w in display_request("get_windows")
                        if w["pid"] == studio.pid and w["mapped"]
                    ),
                    None,
                )

        elif args.wayland:
            env.pop("WAYLAND_DISPLAY", None)
            env.pop("WAYLAND_SOCKET", None)
            runtime = private / "runtime"
            runtime.mkdir(mode=0o700)
            env["XDG_RUNTIME_DIR"] = str(runtime)
            launch_file = private / "niri.json"
            config = private / "niri.kdl"
            config.write_text(
                (
                    args.libsimple
                    / "tests/platform_tests/fixtures/window-features-niri.kdl"
                ).read_text()
            )
            compositor = sp.Popen(
                [
                    "niri",
                    "-c",
                    str(config),
                    "--",
                    "/usr/bin/python3",
                    "-B",
                    "-c",
                    "import json,os,pathlib,sys;pathlib.Path(sys.argv[1]).write_text(json.dumps({k:os.environ[k] for k in ('WAYLAND_DISPLAY','NIRI_SOCKET')}))",
                    str(launch_file),
                ],
                env=env,
                stdout=log,
                stderr=log,
            )
            stack.callback(stop, compositor)
            wait(launch_file.exists, "Wayland compositor")
            env.update(
                json.loads(launch_file.read_text()),
                LIBSIMPLE_PLATFORM_BACKEND="wayland",
                XDG_SESSION_TYPE="wayland",
            )

            def niri(*commands):
                return sp.check_output(
                    ["niri", "msg", *map(str, commands)], env=env, text=True, timeout=8
                )

            nested = sp.check_output(
                ["xdotool", "search", "--onlyvisible", "--name", "niri"],
                env=env,
                text=True,
            ).splitlines()[0]
            sp.run(
                ["xdotool", "windowsize", nested, "2000", "1400"], env=env, check=True
            )
            output_name = next(iter(json.loads(niri("--json", "outputs"))))
            wait(
                lambda: next(iter(json.loads(niri("--json", "outputs")).values()))[
                    "modes"
                ][0]["width"]
                >= 1900,
                "Nested output resized",
            )
            niri("output", output_name, "scale", "1.5")
            desc = json.loads(niri("--json", "outputs"))[output_name]["logical"]
            driver = sp.Popen(
                [
                    str(args.input_driver.resolve()),
                    output_name,
                    str(desc["width"]),
                    str(desc["height"]),
                ],
                env=env,
                stdin=sp.PIPE,
                stdout=sp.PIPE,
                stderr=log,
                text=True,
            )
            stack.callback(stop, driver)
            assert (
                select.select([driver.stdout], [], [], 8)[0]
                and driver.stdout.readline().strip() == "ready"
            )

            def send(command):
                print(command, file=driver.stdin, flush=True)
                assert (
                    select.select([driver.stdout], [], [], 6)[0]
                    and driver.stdout.readline().strip() == "ok"
                )
                time.sleep(0.04)

            def hosted_window():
                return next(
                    (
                        w
                        for w in json.loads(niri("--json", "windows"))
                        if w["pid"] == studio.pid
                    ),
                    None,
                )

        os.environ.update(env)
        os.environ.pop("NO_AT_BRIDGE", None)
        registry = sp.Popen(
            ["/usr/lib/at-spi2-registryd"], env=env, stdout=log, stderr=log
        )
        stack.callback(stop, registry)
        sp.run(
            ["gdbus", "wait", "--session", "--timeout", "6", "org.a11y.atspi.Registry"],
            env=env,
            check=True,
        )
        import gi

        gi.require_version("Atspi", "2.0")
        from gi.repository import Atspi

        assert Atspi.init() == 0
        studio = sp.Popen(
            [str(args.binary.resolve()), "--home", "--verbose"],
            env=env,
            stdout=log,
            stderr=log,
            start_new_session=True,
        )

        def cleanup():
            if studio.poll() is None:
                os.killpg(studio.pid, signal.SIGTERM)
                stop(studio)

        stack.callback(cleanup)

        def xdo(*commands):
            return sp.check_output(
                ["xdotool", *map(str, commands)], env=env, text=True, timeout=8
            ).strip()

        codes = dict(
            zip(
                "abcdefghijklmnopqrstuvwxyz",
                [
                    30,
                    48,
                    46,
                    32,
                    18,
                    33,
                    34,
                    35,
                    23,
                    36,
                    37,
                    38,
                    50,
                    49,
                    24,
                    25,
                    16,
                    19,
                    31,
                    20,
                    22,
                    47,
                    17,
                    45,
                    21,
                    44,
                ],
            )
        )
        codes.update(ctrl=29, alt=56, space=57, enter=28)

        def key(shortcut):
            if not args.wayland:
                xdo("key", shortcut)
                return
            sequence = [codes[k] for k in shortcut.split("+")]
            for code in sequence[:-1]:
                send(f"keydown {code}")
            send(f"key {sequence[-1]}")
            for code in reversed(sequence[:-1]):
                send(f"keyup {code}")

        def type_text(value):
            if not args.wayland:
                xdo("type", "--clearmodifiers", "--delay", "60", value)
                return
            for char in value:
                send(f"key {codes['space' if char == ' ' else char]}")

        def nodes(root):
            root.clear_cache()
            yield root
            for i in range(root.get_child_count()):
                child = root.get_child_at_index(i)
                if child:
                    yield from nodes(child)

        def find(name):
            try:
                return next(
                    (n for n in nodes(Atspi.get_desktop(0)) if n.get_name() == name),
                    None,
                )
            except Exception:
                return None

        def click(node, button=1):
            rect = node.get_component_iface().get_extents(Atspi.CoordType.WINDOW)
            assert rect.width > 0 and rect.height > 0, "Empty accessible bounds"
            x, y = rect.x + rect.width // 2, rect.y + rect.height // 2
            if not args.wayland:
                xdo("mousemove", x, y, "click", button)
            else:
                if args.compositor:
                    rect = hosted_window()["rect"]
                    ox, oy, dx, dy = rect["x"], rect["y"], 0, 0
                else:
                    layout = hosted_window()["layout"]
                    ox, oy = layout["tile_pos_in_workspace_view"]
                    dx, dy = layout.get("window_offset_in_tile", [0, 0])
                send(f"move {round(ox+dx+x)} {round(oy+dy+y)}")
                send("right-down" if button == 3 else "down")
                send("right-up" if button == 3 else "up")

        def editor():
            try:
                return wait(lambda: find("输入问题"), "Assistant editor")
            except TimeoutError:
                screenshot("assistant-failure.png")
                (args.output / "accessible-names.txt").write_text(
                    "\n".join(n.get_name() for n in nodes(Atspi.get_desktop(0)))
                )
                raise

        def text():
            return Atspi.Text.get_text(editor(), 0, -1)

        def screenshot(name):
            if args.wayland and args.compositor:
                display_request(
                    "screenshot path=" + str((args.output / name).resolve())
                )
            elif args.wayland:
                niri(
                    "action",
                    "screenshot-window",
                    "--id",
                    hosted_window()["id"],
                    "--path",
                    (args.output / name).resolve(),
                )
            else:
                sp.run(
                    ["import", "-window", "root", str(args.output / name)],
                    env=env,
                    check=True,
                    timeout=8,
                )

        if args.wayland:
            window = wait(hosted_window, "Studio Wayland window")
            if args.compositor:
                display_request(f"window pid={studio.pid} focus")
            else:
                niri("action", "focus-window", "--id", window["id"])
        else:
            window = wait(
                lambda: (
                    xdo(
                        "search", "--onlyvisible", "--name", "^Simple Studio - Project$"
                    )
                    if studio.poll() is None
                    else None
                ),
                "Studio window",
            )
            xdo("windowmove", window, 0, 0, "windowfocus", window)
        key("ctrl+alt+h")
        editor()
        time.sleep(1)
        click(editor())
        time.sleep(2)
        type_text("dock draft")
        time.sleep(1)
        wait(lambda: text() == "dock draft", "Typed draft")
        screenshot("assistant-docked.png")
        click(wait(lambda: find("Dock tab assistant"), "Assistant tab"), 3)
        click(wait(lambda: find("Float panel"), "Float menu"))
        wait(
            lambda: any(
                n.get_name().startswith("Return floating ")
                for n in nodes(Atspi.get_desktop(0))
            ),
            "Floating panel",
        )
        wait(lambda: text() == "dock draft", "Floating draft retained")

        def floating_editor_fits():
            frame = next(
                (
                    n
                    for n in nodes(Atspi.get_desktop(0))
                    if n.get_name().startswith("Floating frame ")
                ),
                None,
            )
            if not frame:
                return False
            bounds = frame.get_component_iface().get_extents(Atspi.CoordType.WINDOW)
            field = editor().get_component_iface().get_extents(Atspi.CoordType.WINDOW)
            return (
                bounds.y <= field.y
                and field.y + field.height <= bounds.y + bounds.height
            )

        wait(floating_editor_fits, "Editor fits resized floating viewport")
        time.sleep(0.5)
        screenshot("assistant-floating.png")
        back = wait(
            lambda: next(
                (
                    n
                    for n in nodes(Atspi.get_desktop(0))
                    if n.get_name().startswith("Return floating ")
                ),
                None,
            ),
            "Return button",
        )
        click(back)
        wait(lambda: text() == "dock draft", "Returned draft retained")
        click(wait(lambda: find("Dock tab assistant"), "Returned tab"), 3)
        click(wait(lambda: find("Close panel"), "Hide menu"))
        wait(lambda: find("输入问题") is None, "Hidden browser")
        key("ctrl+alt+h")
        wait(lambda: text() == "dock draft", "Reopened draft retained")
        click(editor())
        time.sleep(0.5)
        key("ctrl+a")
        key("ctrl+c")

        def clipboard():
            command = (
                ["wl-paste", "--no-newline", "--type", "text/plain;charset=utf-8"]
                if args.wayland
                else ["xclip", "-selection", "clipboard", "-o"]
            )
            return sp.check_output(
                command, env=env, text=True, timeout=3, stderr=sp.DEVNULL
            )

        wait(lambda: clipboard() == "dock draft", "CEF clipboard round trip", timeout=8)
        key("ctrl+x")
        wait(lambda: text() == "", "Cut selected text")
        key("ctrl+v")
        wait(lambda: text() == "dock draft", "Paste from host clipboard")
        screenshot("assistant-reopened.png")
        if args.images:
            from PIL import Image, ImageDraw

            picture = args.output.resolve() / "design-sketch.png"
            bitmap = Image.new("RGB", (480, 320), "white")
            draw = ImageDraw.Draw(bitmap)
            draw.rectangle((30, 30, 440, 280), outline="black", width=3)
            draw.rectangle((120, 180, 340, 240), outline="black", width=3)
            bitmap.save(picture)
            vector = args.output.resolve() / "design.svg"
            vector.write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 320"><rect width="480" height="320" fill="white"/><rect x="30" y="30" width="410" height="250" fill="#315b8a"/><rect x="120" y="180" width="220" height="60" fill="white"/></svg>'
            )
            command = (
                ["wl-copy", "--type", "image/png"]
                if args.wayland
                else ["xclip", "-selection", "clipboard", "-t", "image/png", "-i"]
            )
            sp.run(command, input=picture.read_bytes(), env=env, check=True, timeout=5)
            click(editor())
            key("ctrl+v")
            try:
                wait(lambda: find("clipboard"), "Pasted image attachment", timeout=10)
            except Exception:
                screenshot("assistant-image-paste-failed.png")
                raise
            screenshot("assistant-image-pasted.png")
            click(wait(lambda: find("移除图片"), "Remove image"))
            wait(lambda: find("clipboard") is None, "Removed image")
            click(wait(lambda: find("附图"), "Choose image"))
            time.sleep(2)
            screenshot("assistant-image-picker.png")
            key("ctrl+l")
            if args.wayland:
                sp.run(
                    ["wl-copy", "--type", "text/plain;charset=utf-8"],
                    input=str(vector).encode(),
                    env=env,
                    check=True,
                    timeout=5,
                )
                key("ctrl+v")
            else:
                xdo("type", "--clearmodifiers", str(vector))
            time.sleep(0.6)
            key("Return" if not args.wayland else "enter")
            time.sleep(0.6)
            key("Return" if not args.wayland else "enter")
            if not args.wayland:
                # GTK may keep the location editor open; activate its explicit Open action.
                opened = find("Open")
                if opened:
                    click(opened)
                else:
                    xdo("mousemove", 1180, 878, "click", 1)
            try:
                wait(
                    lambda: find("design.svg"),
                    "Selected image attachment",
                    timeout=12,
                )
            except Exception:
                screenshot("assistant-image-picker-failed.png")
                print(
                    "accessible names:",
                    [n.get_name() for n in nodes(Atspi.get_desktop(0))],
                    flush=True,
                )
                raise
            screenshot("assistant-image-selected.png")
        if args.ime:
            activate_rime(env)
            xdo("key", "ctrl+a", "BackSpace", "type", "--delay", "90", "nihao")
            time.sleep(0.5)
            screenshot("assistant-chinese-preedit.png")
            xdo("key", "space")
            wait(lambda: "你好" in text(), "System Chinese IME commit")
            screenshot("assistant-chinese-commit.png")
            sp.run(["fcitx5-remote", "-c"], env=env, check=True)
        marker = next((private / "state").rglob("active.json"))
        service_pid = json.loads(marker.read_text())["pid"]
        os.kill(service_pid, signal.SIGTERM)
        click(wait(lambda: find("重试连接"), "Service failure retry"))
        wait(lambda: text() == "", "Browser restarted after service failure")
        screenshot("assistant-retry.png")
        key("ctrl+q")
        assert studio.wait(15) == 0
        wait(
            lambda: not list((private / "state").rglob("active.json")), "Agent stopped"
        )
        print(
            "PASS: real CEF input/clipboard, float/return/hide/reopen, draft retention, retry and shutdown"
        )


if __name__ == "__main__":
    main()
