"""Opt-in Linux integration against a sibling simple-music test build. Run in Xvfb."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from layout_baseline import counter_delta, launch, studio_cost, wait_for


def xdo(*args):
    return subprocess.check_output(["xdotool", *map(str, args)], text=True).strip()


@contextmanager
def release_endpoint(app):
    # The test endpoint serves one session at a time. Reconnect the driver for teardown.
    args = app.peer.args
    app.peer.stdin.close()
    app.peer.wait(timeout=5)
    app.peer.stdout.close()
    app.peer.stderr.close()
    try:
        yield
    finally:
        app.peer = subprocess.Popen(
            args,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
        )


def exercise(app, studio, output, runtime):
    assert not app.call("ping")["inspection_control"]
    app.click("Settings")
    wait_for(app.proc, lambda: "Adjust sound" in app.names(), runtime / "profile/app.log")
    app.click("Adjust sound")
    wait_for(app.proc, lambda: "10-band equalizer" in app.names(), runtime / "profile/app.log")
    # Only the fixture driver needs semantic names. Studio receives one diagnostic subtree at a time.
    semantic = app.inspect()["nodes"]

    def sample(root=0):
        return app.call("inspect", window=app.window, root=root, max_nodes=1024)

    full = sample()
    print("window", len(full["nodes"]), "truncated", full["truncated"], flush=True)
    xdo("mousemove", 1250, 940)

    def counters():
        value = sample()
        assert value["scene"] == full["scene"]
        return value["sequence"], value["frame"]["submitted"]

    time.sleep(0.6)
    before = counters()
    with release_endpoint(app):
        time.sleep(2)
    cost = {"disconnected": counter_delta(before, counters())}
    for tag, name, width, height in [("preset", "Flat", 48, 32), ("reset", "Reset all", 96, 36)]:
        control = next(n for n in semantic if n["name"] == name and n["bounds"][2:] == [width, height])
        root = control["parent"]
        branch = sample(root)
        assert branch["scene"] == full["scene"] and branch["nodes"][0]["node"] == root
        children = [n for n in branch["nodes"] if n["parent"] == root]
        button = next(n for n in children if n["node"] == control["node"])
        assert button["layout"]["width"] == width and button["layout"]["height"] == height
        assert button["has_layout"] and button["bounds"] == button["clip"] == control["bounds"]
        if tag == "preset":
            assert button["source"]["file"].endswith("/SettingsParts.gui") and button["source"]["line"]
        else:
            assert not button["source"]["file"] and not button["source"]["line"]
        log = runtime / f"{tag}.log"
        command = [
            studio,
            "-v",
            "-a",
            "org.simplemusic.NativePlayer.Test",
            "--subtree",
            f'{app.window}:{branch["scene"]}:{root}',
        ]
        with release_endpoint(app), launch(command, log, os.environ) as peer:

            def expect(text):
                wait_for(peer, lambda: text in log.read_text(), log)

            expect("当前子树")
            window = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
            xdo("windowmove", window, 0, 0, "windowraise", window, "windowfocus", window)
            time.sleep(0.3)
            xdo("mousemove", "--window", window, 155, 270 + 36 * children.index(button), "click", 1)
            selected = f'node={button["node"]} parent={root} '
            expect(selected)

            def refresh():
                count = log.read_text().count("当前子树")
                xdo("key", "F5")
                wait_for(peer, lambda: log.read_text().count("当前子树") > count, log)
                assert selected in log.read_text().splitlines()[-2]

            xdo("mousemove", 1250, 940)
            if tag == "preset":
                cost.update(studio_cost(log, refresh))
                print(cost, flush=True)
            xdo("key", "F6")
            expect("focus=layout")
            xdo("key", "End")
            time.sleep(0.4)
            subprocess.run(["import", "-window", window, output / f"{tag}.png"], check=True)
            xdo("key", "ctrl+q")
            assert peer.wait(timeout=5) == 0
    (output / "cost.json").write_text(json.dumps(cost, indent=2) + "\n")
    assert [phase["inspections"] for phase in cost.values()] == [0, 0, 5], cost
    # The player submits frames even without Studio. The static fixture separately asserts zero draws.


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("studio", type=Path)
    parser.add_argument("music", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(args.music / "tests"))
    from native_gui import Session

    sdk = args.studio.resolve().parent / "_deps/libsimple/src/native_gui"
    binary = args.music / "build-native-gui/release/simple-music"
    with tempfile.TemporaryDirectory(prefix="studio-music-") as directory:
        runtime = Path(directory)
        for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET"):
            os.environ.pop(key, None)
        os.environ.update(
            XDG_RUNTIME_DIR=directory,
            XDG_SESSION_TYPE="x11",
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            LD_LIBRARY_PATH=str(sdk),
        )
        app = Session(binary, runtime / "profile", language="en", background=False)
        os.environ.pop("LD_LIBRARY_PATH")
        try:
            assert str(sdk / "libnative_gui.so") in Path(f"/proc/{app.proc.pid}/maps").read_text()
            exercise(app, args.studio, args.output, runtime)
        finally:
            app.close()


if __name__ == "__main__":
    main()
