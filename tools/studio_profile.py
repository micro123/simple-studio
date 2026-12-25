"""Measure matched Studio workloads under X11. Use a fresh output directory."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import shutil
import statistics
import subprocess as sp
import sys
import tempfile
import time

from authoring import BUILD, ROOT, Plan, dump
from studio_project import HOST, MODULE, change

NATIVE = BUILD / "studio-benchmark"


def identity(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def profile(out, count):
    runs = []
    target = BUILD / "studio-frame-target"
    studio = BUILD / "simple-studio"
    for i in range(count):
        folder = out / str(i + 1)
        sp.run(
            [
                sys.executable,
                "-B",
                ROOT / "tests/frame_navigation.py",
                studio,
                target,
                folder,
            ],
            check=True,
            timeout=65,
        )
        costs = json.loads((folder / "cost.json").read_text())
        sessions = [
            json.loads(line)
            for line in (folder / "frames.jsonl").read_text().splitlines()
        ]
        slow = max(sessions[1]["frames"], key=lambda f: f["host_ns"])
        runs.append(
            dict(
                samples=str(folder.relative_to(out) / "frames.jsonl"),
                cost=costs,
                slow=slow,
                overhead_ns={
                    mode: {
                        metric: costs[mode][metric] - costs["off"][metric]
                        for metric in ("p50_ns", "p95_ns")
                    }
                    for mode in ("on", "stopped")
                },
            )
        )
    return dict(
        scene="studio.frame / Pulse / F6 x 30, F7, F8, F9",
        backend="software",
        gpu_ns=None,
        binaries={p.name: identity(p) for p in (studio, target)},
        runs=runs,
        median_p50_ns={
            mode: statistics.median(r["cost"][mode]["p50_ns"] for r in runs)
            for mode in ("off", "on", "stopped")
        },
    )


def fixed():
    native = sp.check_output([NATIVE], text=True, timeout=15).splitlines()
    start = time.perf_counter_ns()
    result = []
    for i in range(1024):
        row = []
        for j in range(32):
            x = j * 0.32 + i * 0.24
            row.append(math.floor(58 + 38 * math.sin(x) + 14 * math.sin(2 * x) + 0.5))
        result.append(row)
    elapsed = time.perf_counter_ns() - start
    if [list(map(int, line.split())) for line in native[1:]] != result:
        raise ValueError("Python 与 C++ 固定输入输出不一致")
    return dict(samples=1024 * 32, python_ns=elapsed, cpp_ns=int(native[0]))


def observe(command, log, env, fail=False):
    with log.open("wb") as stream:
        process = sp.Popen(command, stdout=stream, stderr=sp.STDOUT, env=env)
    try:
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline and process.poll() is None:
            data = log.read_text(errors="replace")
            events = [
                json.loads(s[7:])
                for s in data.split("\n")[:-1]
                if s.startswith("STUDIO ")
            ]
            if fail:
                for e in events:
                    if (
                        e["kind"] == "callback"
                        and e["failed"]
                        and e["name"] in ("created", "received")
                        and "increment overflow probe" in data
                    ):
                        return dict(
                            stage="service",
                            callback=e["name"],
                            method="counter.math.increment",
                            input=2**63 - 1,
                        )
            else:
                frames = []
                last = -1
                for e in events:
                    if e["kind"] == "property" and e["name"] == "stats":
                        match = re.match(r"Frame (\d+)", e["value"])
                        if match:
                            last = int(match[1])
                    elif e["kind"] == "frame":
                        if not e["calls"]:
                            last = e["submitted"]
                        if last == len(frames) + 1:
                            frames.append(e)
                if len(frames) >= 21:
                    times = sorted(f["host_ns"] for f in frames[1:21])
                    rss = int(
                        re.search(
                            r"VmRSS:\s+(\d+)",
                            Path(f"/proc/{process.pid}/status").read_text(),
                        )[1]
                    )
                    return dict(
                        frames=len(times),
                        p50_ns=times[9],
                        p95_ns=times[18],
                        rss_kib=rss,
                        script_calls=frames[20]["calls"] - frames[0]["calls"],
                    )
            time.sleep(0.04)
        raise RuntimeError(f"{command} 未得到目标采样\n" + log.read_text()[-1100:])
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=6)


def benchmark(out):
    with tempfile.TemporaryDirectory(prefix="studio-bench-") as temp:
        root = Path(temp)
        env = dict(
            os.environ,
            XDG_DATA_HOME=temp,
            XDG_STATE_HOME=temp,
            XDG_RUNTIME_DIR=temp,
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
        )
        project = root / "scope"
        change(Plan(project), "new", ["mixed", "dashboard"]).apply()
        build = [
            sys.executable,
            "-B",
            ROOT / "tools/studio_project.py",
            "build",
            project,
        ]
        service = project / "native/service.cpp"
        source = service.read_text()
        service.write_text("#error STUDIO_BUILD_TEST\n" + source)
        with (out / "build.log").open("w") as log:
            broken = sp.run(build, stdout=log, stderr=sp.STDOUT, env=env, timeout=90)
        if (
            not broken.returncode
            or "STUDIO_BUILD_TEST" not in (out / "build.log").read_text()
        ):
            raise RuntimeError("未捕获预期的构建错误")
        service.write_text(source)
        sp.run(build, check=True, env=env, timeout=90)
        host = [
            HOST,
            project,
            "--backend",
            "x11",
            "--renderer",
            "software",
            "--diagnostics",
            "--observe",
            "stats",
        ]
        failed = sp.run(
            host + ["--frames", "1"],
            capture_output=True,
            text=True,
            env=env,
            timeout=15,
        )
        (out / "load.log").write_text(failed.stdout + failed.stderr)
        if not failed.returncode or MODULE not in failed.stderr:
            raise RuntimeError("插件缺失没有定位到模块 " + failed.stderr)
        plugin = Path(shutil.copy2(project / "build-Release" / MODULE, project))
        lua = project / "model.lua"
        source = lua.read_text()
        lua.write_text(
            source.replace(
                'self.pending = assert(host.native:call(self.source, "sample", self.sequence, "received"))',
                """host.log:info("increment overflow probe")
      self.pending = assert(host.native:call(self.source, "increment", 9223372036854775807, "received"))""",
            )
        )
        service_failure = observe(host, out / "service.log", env, True)
        lua.write_text(source)
        page = root / "Native.gui"
        page.write_text(
            (project / "Main.gui")
            .read_text()
            .replace('on Click { script.Call("toggle") }', "")
        )
        return dict(
            scene="Scope / 600x320 / 32 points / 120 ms / frames 2..21",
            binaries={p.name: identity(p) for p in (NATIVE, HOST, plugin)},
            backend="software",
            gpu_ns=None,
            calculation=fixed(),
            native=observe([NATIVE, page], out / "native.log", env),
            mixed=observe(host, out / "mixed.log", env),
            faults=[
                dict(stage="build", location="native/service.cpp:1"),
                dict(stage="load", module=MODULE),
                service_failure,
            ],
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=["profile", "benchmark"])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--runs", type=int, default=2)
    args = parser.parse_args()
    if args.runs < 2:
        parser.error("至少两次采样")
    args.out.mkdir(parents=True)
    result = (
        profile(args.out, args.runs)
        if args.operation == "profile"
        else benchmark(args.out)
    )
    result.update(platform=platform.platform(), python=platform.python_version())
    (args.out / "performance.json").write_text(dump(result))
