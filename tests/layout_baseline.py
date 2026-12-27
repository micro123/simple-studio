"""Compare accepted in-process geometry with the source-built DevTools IPC peer."""

import argparse
from contextlib import contextmanager
import json
import math
import os
import re
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


@contextmanager
def launch(command, output, env):
    with output.open("wb") as stream:
        child = subprocess.Popen(command, env=env, stdout=stream, stderr=stream)
    try:
        yield child
    except Exception:
        if "STUDIO_ARTIFACTS" in env and child.poll() is None:
            try:
                subprocess.run(
                    ["import", "-window", "root", Path(env["STUDIO_ARTIFACTS"]) / "failure.png"],
                    env=env,
                    timeout=4,
                )
            except (OSError, subprocess.TimeoutExpired):
                pass
        raise
    finally:
        if child.poll() is None:
            child.terminate()
        child.wait(timeout=5)


def wait_for(process, predicate, log, *, timeout=8):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and process.poll() is None:
        value = predicate()
        if value:
            return value
        time.sleep(0.03)
    raise RuntimeError(f"Expected state missing ({process.poll()}): {log.read_text()[-500:]}")


def snapshots(log):
    # The target may be writing a frame while we read its output.
    return [json.loads(line) for line in log.read_text().split("\n")[:-1] if line.startswith('{"window":')]


def counter_delta(before, after):
    # One extra inspection is the measurement at the right boundary.
    return {"inspections": after[0] - before[0] - 1, "frames": after[1] - before[1]}


def studio_cost(log, refresh):
    def boundary():
        refresh()
        match = re.search(r"sample=(\d+).*frame=(\d+)", log.read_text().splitlines()[-2])
        return tuple(map(int, match.groups()))

    time.sleep(0.6)
    before = boundary()
    time.sleep(2)
    after = boundary()
    started = time.monotonic()
    for step in range(5):
        refresh()
        time.sleep(max(0, started + 0.4 * (step + 1) - time.monotonic()))
    return {"idle": counter_delta(before, after), "refresh": counter_delta(after, boundary())}


def inspect(peer, window):
    # Measure the compact --stdio response envelope before Python decoding.
    command = json.dumps(dict(op="inspect", window=window, max_nodes=1024)).encode() + b"\n"
    start = time.perf_counter_ns()
    peer.stdin.write(command)
    peer.stdin.flush()
    raw = peer.stdout.readline()
    elapsed = (time.perf_counter_ns() - start) / 1e6
    assert raw, "DevTools closed the diagnostic channel"
    reply = json.loads(raw)
    assert reply["ok"], reply
    assert b"Apply" not in raw, "A button caption leaked into the diagnostic response"
    return reply["result"], len(raw.rstrip(b"\n")), elapsed


def compare(local, wire):
    assert local["truncated"] == wire["truncated"] and local["bytes"] == wire["bytes"]
    assert (local["window"], local["scene"], local["frame"]) == (
        wire["window"],
        wire["scene"],
        wire["frame"]["submitted"],
    )
    assert local["sequence"] < wire["sequence"]
    assert len(wire["nodes"]) == local["count"]
    for row, node in zip(local["nodes"], wire["nodes"]):
        for key in ("node", "parent", "type", "name", "source", "has_layout"):
            assert row[key] == node[key], (row["node"], key, row[key], node[key])
        assert row["has_layout"]
        for key in ("bounds", "clip"):
            assert len(node[key]) == 4
            assert all(math.isclose(x, y, abs_tol=1e-4) for x, y in zip(row[key], node[key])), (row, key)
        assert node["overlay"] is row["overlay"]
        layout = node["layout"]
        for key in (
            "width",
            "height",
            "min_width",
            "min_height",
            "max_width",
            "max_height",
            "margin",
            "padding",
            "gap",
            "flex",
            "row",
            "column",
            "row_span",
            "column_span",
        ):
            assert layout[key] == row[key], (row["node"], key, row[key], layout[key])
        for key in ("horizontal_alignment", "vertical_alignment"):
            assert layout[key] == ("Stretch", "Start", "Center", "End")[row[key]]


def cases(local, wire, width, scroll):
    assert not wire["truncated"] and len(wire["nodes"]) == local["count"] == 15
    assert local["nodes"][0]["bounds"] == [0, 0, width, 560]
    rows = {n["name"]: n for n in local["nodes"]}
    assert local["viewport"] == width - 248 and local["scroll"] == scroll
    for name in ("A1", "A2", "A3", "A4"):
        button = rows[name]
        parent = rows[name + "View"]
        assert button["parent"] == parent["node"] and parent["type"] == "Scroll"
        assert button["source"]["file"] == "tests/layout_target.cpp" and button["source"]["line"] > 0
        assert button["width"] == (None if name == "A1" else 144)
        assert button["height"] == 40 and button["margin"] == [120, 6, 0, 0]
        assert button["padding"] == [14, 9, 14, 9] and not button["overlay"]
        assert button["min_width"] == 0 and button["max_width"] is None
        assert button["column"] is None and button["column_span"] == 1
        assert parent["bounds"][2] == width - (248 if name == "A3" else 48)
        x, y, w, h = button["bounds"]
        assert x == 144 - (scroll if name == "A3" else 0)
        assert h == 40 and (0 < w < 144 if name == "A1" else w == 144)
        clipped = name == "A3" and width == 480 and scroll == 0
        assert button["clip"] == [x, y, 112 if clipped else w, h]
    styles = [n["style"] for n in wire["nodes"] if n["type"] == "Button"]
    assert len(styles) == 4 and all(s == styles[0] for s in styles)
    assert styles[0]["font_family"] == "Lato" and styles[0]["font_size"] == 16


def measure(peer, sample, count):
    results = []
    for _ in range(count):
        response, size, elapsed = inspect(peer, sample["window"])
        assert response["scene"] == sample["scene"] and response["window"] == sample["window"]
        assert response["sequence"] > (results[-1]["sequence"] if results else sample["sequence"])
        assert response["frame"]["submitted"] == sample["frame"]["submitted"]
        assert response["bytes"] == sample["bytes"] and len(response["nodes"]) == len(sample["nodes"])
        assert response["truncated"] == sample["truncated"]
        results.append(dict(sequence=response["sequence"], encoded=size, ms=elapsed))
    times = sorted(item["ms"] for item in results)
    return dict(
        nodes=len(sample["nodes"]),
        logical=sample["bytes"],
        truncated=sample["truncated"],
        encoded=[min(r["encoded"] for r in results), max(r["encoded"] for r in results)],
        median_ms=statistics.median(times),
        p95_ms=times[math.ceil(0.95 * count) - 1],
        samples=results,
    )


def exercise(args, runtime, large):
    env = dict(
        os.environ,
        XDG_RUNTIME_DIR=runtime,
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    output = args.output / ("large" if large else "cases")
    output.mkdir(parents=True, exist_ok=True)
    log = output / "local.jsonl"

    def xdo(*values):
        return subprocess.check_output(["xdotool", *map(str, values)], env=env, text=True).strip()

    def shot(window, name):
        if args.screenshots:
            time.sleep(0.2)
            subprocess.run(["import", "-window", window, output / (name + ".png")], env=env, check=True)

    def save(name, data):
        (output / (name + ".json")).write_text(json.dumps(data, indent=2) + "\n")

    with launch([args.target] + (["--large"] if large else []), log, env) as target:
        wait_for(target, lambda: len(snapshots(log)) >= 2, log)
        early = snapshots(log)[0]
        assert early["frame"] == 0 and all(not n["has_layout"] for n in early["nodes"])
        assert all("bounds" not in n and "clip" not in n for n in early["nodes"])
        window = xdo("search", "--onlyvisible", "--name", "^Studio layout fixture$")
        xdo("windowmove", window, 0, 0, "windowfocus", window, "mousemove", 1400, 850)

        def capture(name, width, scroll):
            def accepted():
                local = snapshots(log)[-1]
                if (
                    local["truncated"]
                    or local["nodes"][0].get("bounds") != [0, 0, width, 560]
                    or local.get("scroll", 0) != scroll
                ):
                    return None
                wire, size, _ = inspect(peer, local["window"])
                if (local["frame"], local["scene"]) != (wire["frame"]["submitted"], wire["scene"]):
                    return None
                return local, wire, size

            local, wire, size = wait_for(target, accepted, log)
            assert not local["truncated"]
            data = dict(local=local, wire=wire, encoded=size)
            assert [(n["node"], n["parent"]) for n in early["nodes"]] == [
                (n["node"], n["parent"]) for n in local["nodes"]
            ]
            if large:
                assert local["count"] == 257 and 0 < len(wire["nodes"]) < 257 and wire["truncated"]
                limited = next(s for s in snapshots(log) if s["frame"] == local["frame"] and s["truncated"])
                data["limited"] = limited
                compare(limited, wire)
                for full, part in zip(local["nodes"], limited["nodes"]):
                    assert full["node"] == part["node"] and full["parent"] == part["parent"]
            else:
                compare(local, wire)
                cases(local, wire, width, scroll)
            save(name, data)
            shot(window, name)
            print(name, "frame", local["frame"], "local/IPC", local["sequence"], wire["sequence"])
            return wire

        with subprocess.Popen(
            [args.peer, "--stdio", "--application", "studio.layout"],
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
        ) as peer:
            try:
                sample = capture("large" if large else "wide", 720, 0)
                # Warm the same connection and wait out initial exposure events.
                for _ in range(3):
                    sample, _, _ = inspect(peer, sample["window"])
                report = measure(peer, sample, args.samples)
                save("budget", report)
                print(output.name, {k: v for k, v in report.items() if k != "samples"})
                if not large:
                    xdo("windowsize", window, 480, 560)
                    narrow = capture("narrow", 480, 0)
                    xdo("key", "F6")
                    capture("restored", 480, 32)
                    xdo("key", "F6")
                    capture("reset", 480, 0)
            finally:
                peer.stdin.close()
                peer.wait(timeout=5)

        if args.cost:
            time.sleep(0.6)
            frame = snapshots(log)[-1]["frame"]
            time.sleep(2)
            disconnected = snapshots(log)[-1]["frame"] - frame
        ui_log = output / "studio.log"
        with launch([args.studio, "-v", "-a", "studio.layout"], ui_log, env) as studio:
            expected = f"当前窗口 {len(sample['nodes'])} 个节点"
            wait_for(studio, lambda: expected in ui_log.read_text(), ui_log)
            assert ("仅显示部分控件" in ui_log.read_text()) == large
            native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
            xdo("windowraise", native, "windowfocus", native)
            if not large:
                button = next(n for n in narrow["nodes"] if n["name"] == "A3")

                def select_view():
                    xdo("mousemove", "--window", native, 160, 483, "click", 1)
                    return f"node={button['parent']} parent=" in ui_log.read_text()

                wait_for(studio, select_view, ui_log)
                xdo("key", "Right")

                def select_button():
                    xdo("mousemove", "--window", native, 160, 519, "click", 1)
                    return f"node={button['node']} parent={button['parent']}" in ui_log.read_text()

                wait_for(studio, select_button, ui_log)
            xdo("mousemove", 1400, 850)
            if args.cost:

                def refresh():
                    count = ui_log.read_text().count(expected)
                    xdo("key", "F5")
                    wait_for(studio, lambda: ui_log.read_text().count(expected) > count, ui_log)

                cost = studio_cost(ui_log, refresh)
                cost["disconnected_frames"] = disconnected
                save("cost", cost)
                assert disconnected == 0 and cost["idle"] == {"inspections": 0, "frames": 0}, cost
                assert cost["refresh"] == {"inspections": 5, "frames": 0}, cost
            shot(native, "studio")
            xdo("key", "ctrl+q")
            assert studio.wait(timeout=5) == 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("studio", "target", "peer"):
        parser.add_argument(name, type=Path)
    parser.add_argument("output", type=Path, nargs="?")
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--cost", action="store_true")
    parser.add_argument("--screenshots", action="store_true")
    args = parser.parse_args()
    if args.samples < 1:
        parser.error("--samples must be positive")
    with tempfile.TemporaryDirectory(prefix="studio-baseline-") as scratch:
        if args.output is None:
            args.output = Path(scratch)
        for large in (False, True):
            with tempfile.TemporaryDirectory(prefix="studio-layout-") as runtime:
                exercise(args, runtime, large)
