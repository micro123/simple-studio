"""Exercise frame history and measure matched fixed batches on a private X11 display."""

import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

from x11_matrix import parse_args
from layout_baseline import launch, wait_for


def exercise(args, directory):
    env = dict(
        os.environ,
        XDG_RUNTIME_DIR=str(directory),
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    scale = args.scale
    log = directory / "studio.log"
    frames = directory / "target.log"
    offset = 0

    def xdo(*args):
        return subprocess.check_output(["xdotool", *map(str, args)], env=env, text=True).strip()

    def key(window, name):
        xdo("windowraise", window, "windowfocus", window, "key", name)

    def click(window, x, y, button=1):
        xdo(
            "windowraise",
            window,
            "windowfocus",
            window,
            "mousemove",
            "--window",
            window,
            x * scale,
            y * scale,
            "click",
            button,
        )

    def expect(pattern):
        nonlocal offset
        match = wait_for(ui, lambda: re.search(pattern, log.read_text()[offset:]), log)
        offset += match.end()
        return match

    def shot(name):
        if args.output:
            args.output.mkdir(exist_ok=True, parents=True)
            time.sleep(0.2)
            subprocess.run(["import", "-window", native, args.output / (name + ".png")], env=env, check=True)

    def scroll_shot(name, steps):
        if args.output:
            for _ in range(steps):
                click(native, 942, 595, 5)
            shot(name)

    def start(mouse=False):
        if mouse:
            click(native, 556, 35)
        else:
            key(native, "F10")
        expect("正在采集目标窗口的提交帧")
        expect(r"frame session=\d+ frame=\d+")

    def stop():
        key(native, "F10")
        expect("已停止帧采集")
        return log.read_text().rsplit("帧分析  ·  ", 1)[1]

    def idle():
        time.sleep(0.22)
        before = frames.read_text()
        time.sleep(0.35)
        assert frames.read_text() == before, frames.read_text()[-450:]

    def batch(number):
        key(app, "F6")
        wait_for(target, lambda: f"done={number}\n" in frames.read_text(), frames)
        rows = re.findall(
            rf"frame=(\d+) batch={number} ns=(\d+) record=(\d+) pixels=(\d+) layouts=(\d+)",
            frames.read_text(),
        )
        assert len(rows) == 30 and all(int(row[3]) == 0 for row in rows), rows
        assert len({row[4] for row in rows}) == 1
        times = sorted(int(row[1]) for row in rows)
        rss = int(re.search(r"VmRSS:\s+(\d+)", Path(f"/proc/{target.pid}/status").read_text())[1])
        return dict(frames=len(times), p50_ns=times[14], p95_ns=times[28], max_ns=times[-1], rss_kib=rss)

    with launch([args.fixture], frames, env) as target:
        wait_for(target, lambda: "frame=" in frames.read_text(), frames)
        app = xdo("search", "--onlyvisible", "--name", "^Studio frame fixture$")
        xdo("windowmove", app, 0, 0)
        with launch(
            [args.studio, "--frame-report", directory / "frames.jsonl", "-v", "-a", "studio.frame"]
            + (["--light"] if args.light else []),
            log,
            env,
        ) as ui:
            try:
                expect("已读取 1 个窗口")
                native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
                xdo("windowmove", native, 0, 0)
                xdo("windowraise", native, "windowfocus", native)
                if os.getenv("STUDIO_TEST_GL"):
                    start()
                    for _ in range(2):
                        key(app, "F4")
                        time.sleep(0.3)
                    stop()
                    sample = json.loads((directory / "frames.jsonl").read_text().splitlines()[-1])
                    assert sample["backend"] == "opengl" and sample["gpu_ns"] is None
                    resources = [f["resources"] for f in sample["frames"]]
                    assert any(r["image_live"] and r["image_bytes"] == 8 for r in resources), resources
                    assert resources[-1]["image_live"] == 0 and resources[-1]["image_retired"] > 0, resources
                    shot("opengl")
                    scroll_shot("textures", 16)
                    key(native, "ctrl+q")
                    assert ui.wait(timeout=5) == 0
                    return
                idle()
                start(True)
                shot("recording")
                idle()
                report = stop()
                assert "采集期间没有成功提交帧" in report, report
                shot("idle")
                costs = {"off": batch(1)}
                start()
                costs["on"] = batch(2)
                before_slow = len(frames.read_text())
                key(app, "F7")
                slow = wait_for(
                    target,
                    lambda: re.search(
                        r"frame=(\d+) batch=0 ns=\d+ record=(\d{8,}) pixels=\d+ layouts=(\d+)",
                        frames.read_text()[before_slow:],
                    ),
                    frames,
                )
                assert int(slow[2]) >= 22_000_000
                report = stop()
                assert f"帧 #{slow[1]} " in report and "最慢" in report, report
                assert "实际布局  1 次" in report and "排列边界" in report, report
                assert "TextBlock  Pulse  #2 是 31 帧的最后请求者" in report, report
                assert f"录制  {int(slow[2])/1e6:.3f}" in report, report
                assert "#3    布局 0    重绘 2" in report and "#2    布局 1" in report, report
                assert "同帧合并 2 次" in report, report
                rows = json.loads((directory / "frames.jsonl").read_text().splitlines()[-1])["frames"]
                row = max(rows, key=lambda f: f["host_ns"])
                assert row["submission"] == int(slow[1])
                assert row["draw"]["node"] == 2 and row["draw"]["peak_ns"] >= 22_000_000
                assert row["measure"]["calls"] and row["damage_px"] is not None
                shot("slow")
                key(native, "alt+Left")
                expect(f"帧 #{int(slow[1])-1} ")
                expect("实际重绘  0 像素")
                shot("previous")
                click(native, 605, 340)
                expect(f"帧 #{rows[0]['submission']} ")
                shot("first")
                click(native, 927, 390)
                expect(f"帧 #{rows[1]['submission']} ")
                click(native, 650, 390)
                expect(f"帧 #{rows[0]['submission']} ")
                click(native, 785, 390)
                expect(f"帧 #{slow[1]} ")
                key(native, "alt+Left")
                expect(f"帧 #{int(slow[1])-1} ")
                key(native, "alt+Right")
                expect(f"帧 #{slow[1]} ")
                scroll_shot("details", 12)
                scroll_shot("regions", 6)
                key(native, "F5")
                expect("已读取 1 个窗口")
                idle()
                costs["stopped"] = batch(3)
                print(json.dumps(costs), flush=True)
                start()
                key(app, "F8")
                wait_for(target, lambda: "done=4" in frames.read_text(), frames)
                report = stop()
                assert re.search(r"120 帧.*\n不完整，丢失 [1-9]\d* 帧", report), report
                shot("overflow")
                start()
                key(app, "F9")
                time.sleep(0.25)
                report = stop()
                rows = json.loads((directory / "frames.jsonl").read_text().splitlines()[-1])["frames"]
                assert any(
                    f["binding"]["calls"] and f["binding"]["node"] and f["damage_px"][2] > 0 for f in rows
                ), rows
                shot("binding")
                start()
                before_click = len(frames.read_text())
                click(app, 100, 44)
                wait_for(
                    target, lambda: re.search(r"record=\d{8,}", frames.read_text()[before_click:]), frames
                )
                report = stop()
                assert "按下" in report and "已消费" in report, report
                scroll_shot("deliveries", 17)
                start()
                click(native, 990, 112)
                expect("已断开连接")
                key(native, "ctrl+q")
                assert ui.wait(timeout=5) == 0 and target.poll() is None
                if args.output:
                    (args.output / "frames.jsonl").write_bytes((directory / "frames.jsonl").read_bytes())
                    (args.output / "cost.json").write_text(json.dumps(costs, indent=2))
            finally:
                if args.output:
                    args.output.mkdir(exist_ok=True, parents=True)
                    (args.output / "studio.log").write_text(log.read_text())
                    (args.output / "target.log").write_text(frames.read_text())


if __name__ == "__main__":
    args = parse_args()
    with tempfile.TemporaryDirectory(prefix="studio-frame-") as directory:
        exercise(args, Path(directory))
