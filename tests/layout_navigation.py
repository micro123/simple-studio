"""Drive authorized picking and snapshot-local navigation on isolated X11 windows."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from layout_baseline import launch, snapshots, wait_for


def exercise(studio, fixture, runtime, large, output, scale, light, measure):
    env = dict(
        os.environ,
        XDG_RUNTIME_DIR=runtime,
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    log = runtime / "studio.log"
    frames = runtime / "target.log"
    offset = 0

    def xdo(*args):
        return subprocess.check_output(["xdotool", *map(str, args)], env=env, text=True).strip()

    def click(window, x, y):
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
            1,
        )

    def key(window, *keys):
        xdo("windowraise", window, "windowfocus", window, "key", *keys)

    def expect(pattern):
        nonlocal offset
        match = wait_for(ui, lambda: re.search(pattern, log.read_text()[offset:]), log)
        offset += match.end()
        return match

    def shot(name):
        if output:
            out = output
            out.mkdir(parents=True, exist_ok=True)
            xdo("mousemove", 1450 * scale, 950 * scale)
            time.sleep(0.2)
            subprocess.run(["import", "-window", native, out / (name + ".png")], env=env, check=True)

    def pick():
        def started():
            click(native, 800, 112)
            return "请在目标窗口点击控件" in log.read_text()[offset:]

        wait_for(ui, started, log)
        expect("请在目标窗口点击控件")

    def trace(node, height, caption, name):
        key(native, "F8")
        expect("等待下一次布局")
        time.sleep(0.25)
        if height:
            xdo("windowsize", app, 480 * scale, height * scale)
        else:
            key(app, "F6")
        observed = expect(rf"trace=\d+ node={node} frame=(\d+) 可用 116 dp .*{caption}")
        frame = int(observed.group(1))
        assert any(row["frame"] == frame for row in snapshots(frames))
        expect("按 F5 返回最新快照")
        shot(name)

    def trace_cost():
        # Each resize naturally produces layout. The fixture inspects once per submitted frame.
        def resize_series(phase):
            start = accepted(lambda s: True)
            for step in range(20):
                height = 580 if step % 2 == 0 else 570
                xdo("windowsize", app, 480 * scale, height * scale)
                accepted(lambda s: s["nodes"][0]["bounds"][3] == height)
                time.sleep(0.05)
            end = accepted(lambda s: True)
            delta = end["frame"] - start["frame"]
            extra = end["sequence"] - start["sequence"] - delta
            print(phase, "frames", delta, "extra inspections", extra, flush=True)
            assert delta >= 20 and extra == 0
            return start["frame"], end["frame"]

        resize_series("off")
        key(native, "F8")
        expect("等待下一次布局")
        time.sleep(0.25)
        first, last = resize_series("capture")
        result = expect(r"trace=\d+ node=14 frame=(\d+)")
        assert first < int(result.group(1)) <= last
        expect("按 F5 返回最新快照")
        resize_series("stopped")
        assert "trace=" not in log.read_text()[offset:]

    def accepted(predicate):
        def check():
            values = snapshots(frames)
            if values and values[-1]["frame"] and predicate(values[-1]):
                return values[-1]

        return wait_for(target, check, frames)

    with launch([fixture, "--pick"] + (["--large"] if large else []), frames, env) as target:
        accepted(lambda s: True)
        app = xdo("search", "--onlyvisible", "--name", "^Studio layout fixture$")
        xdo("windowmove", app, 0, 0, "windowsize", app, 480 * scale, 560 * scale)
        current = accepted(lambda s: s["nodes"][0]["bounds"][2] == 480)
        with launch([studio, "-v", "-a", "studio.layout"] + (["--light"] if light else []), log, env) as ui:
            expect("已读取 1 个窗口")
            native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
            xdo("windowmove", native, 0, 0)
            assert f"Geometry: {1060 * scale}x{810 * scale}" in xdo("getwindowgeometry", native)
            if large:
                expect("仅显示部分控件")
                key(app, "F6")
                sample = accepted(lambda s: s["count"] == 257 and s["nodes"][-1]["clip"][3] > 0)
                x, y, w, h = sample["nodes"][-1]["clip"]
                pick()
                click(app, int(x + w / 2), int(y + h / 2))
                expect("仅显示部分控件。拾取目标不在当前样本中")
                assert log.read_text().count("node=") == 1
                shot("missing")
            else:
                shot("initial")
                time.sleep(0.3)
                click(native, 68, 342)
                click(native, 165, 378)
                expect("node=5 parent=4")
                shot("declaration")
                key(native, "F6")
                if expect("focus=(tree|layout)").group(1) == "tree":
                    key(native, "F6")
                    expect("focus=layout")
                key(native, "End")
                shot("source")
                pick()
                click(app, 185, 235)
                expect("node=8 parent=7")
                expect("已读取")
                trace(8, 570, "文字宽度未超出", "trace-short")
                key(native, "F5")
                expect("已读取")
                pick()
                click(app, 185, 335)
                seq = expect(r"node=11 parent=10 sample=(\d+) back=0 右侧超出 32 dp").group(1)
                expect("已读取")
                shot("picked")
                click(native, 880, 185)
                expect(f"node=10 parent=1 sample={seq} back=1")
                shot("parent")
                click(native, 976, 185)
                expect(f"node=11 parent=10 sample={seq} back=0")
                key(native, "alt+p", "alt+p", "alt+b", "alt+b")
                expect(f"node=1 parent=0 sample={seq} back=2")
                expect(f"node=11 parent=10 sample={seq} back=0")
                key(native, "F5")
                restored = expect(r"node=11 parent=10 sample=(\d+) back=0 右侧超出 32 dp")
                assert int(restored.group(1)) > int(seq)
                expect("已读取")
                shot("refreshed")
                trace(11, 560, "文字宽度未超出.*右侧超出 32 dp", "trace-viewport")
                trace(11, None, "文字宽度未超出.*裁剪宽 144 dp", "trace-scrolled")
                accepted(lambda s: s["scroll"] == 32)
                key(native, "F5")
                expect("node=11 parent=10 .*无法判断文字是否完整")
                expect("已读取")
                pick()
                key(app, "Escape")
                expect("已取消拾取")
                pick()
                click(native, 990, 112)
                expect("已取消拾取")
                key(native, "alt+p", "alt+b")
                expect("node=11 parent=10")
                key(native, "F8")
                expect("等待下一次布局")
                time.sleep(0.25)
                key(app, "F7")
                accepted(lambda s: any(n["name"] == "A3" and n["node"] != 11 for n in s["nodes"]))
                expect("控件已失效，请刷新后重新选择")
                key(native, "F5")
                expect("原选择已失效")
                shot("replaced")
                pick()
                click(app, 185, 440)
                expect("node=14 parent=13 .*无法判断文字是否完整")
                expect("已读取")
                shot("long-text")
                if measure:
                    # A focus change after picking repaints the target independently of layout.
                    xdo("windowraise", native, "windowfocus", native)
                    time.sleep(0.6)
                    frame = accepted(lambda s: True)["frame"]
                    key(native, "F8")
                    expect("等待下一次布局")
                    time.sleep(3)
                    expect("等待结束，目标没有发生新布局")
                    end = accepted(lambda s: True)["frame"]
                    print("waiting frames", end - frame, flush=True)
                    assert frame == end
                    trace_cost()
                    xdo("windowsize", app, 480 * scale, 560 * scale)
                    accepted(lambda s: s["nodes"][0]["bounds"][3] == 560)
                click(native, 803, 35)
                expect("等待下一次布局")
                shot("waiting")
                key(native, "F8")
                expect("已取消追踪")
                trace(14, 570, "文字宽度超出可用空间", "trace-long")
                key(native, "Page_Down")
                shot("trace-scroll")
                key(native, "F5")
                expect("已读取")
                xdo("windowsize", native, 850 * scale, 550 * scale)
                key(native, "F6")
                if expect("focus=(tree|layout)").group(1) == "tree":
                    key(native, "F6")
                    expect("focus=layout")
                shot("minimum")
                key(native, "End")
                shot("scrolled")
                key(native, "F6")
                expect("focus=tree")
                key(native, "alt+p")
                expect("node=13 parent=1")
            assert "Apply" not in log.read_text()
            key(native, "ctrl+q")
            assert ui.wait(timeout=5) == 0 and target.poll() is None

        if not large:
            scope = f'{current["window"]}:{current["scene"]}:4'
            offset = 0
            with launch(
                [studio, "-v", "-a", "studio.layout", "--subtree", scope] + (["--light"] if light else []),
                log,
                env,
            ) as ui:
                expect("node=4 parent=1")
                expect("当前子树 2 个节点")
                native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
                xdo("windowmove", native, 0, 0)
                shot("subtree")
                time.sleep(0.3)
                click(native, 160, 270)
                expect("node=5 parent=4")
                key(native, "alt+p", "alt+b", "F5")
                expect("node=4 parent=1")
                expect("node=5 parent=4")
                expect("当前子树 2 个节点")
                key(native, "ctrl+q")
                assert ui.wait(timeout=5) == 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("studio")
    parser.add_argument("fixture")
    parser.add_argument("output", nargs="?", type=Path)
    parser.add_argument("--matrix", action="store_true")
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--private-dpi", type=int, choices=(96, 192))
    args = parser.parse_args()
    if args.matrix:
        if not args.output:
            parser.error("--matrix requires an output directory")
        for dpi in (96, 192):
            for theme in ("dark", "light"):
                folder = args.output / f"{theme}-{dpi}"
                print(folder, flush=True)
                subprocess.run(
                    [
                        "xvfb-run",
                        "-a",
                        "-s",
                        f"-screen 0 3000x2000x24 -noreset -dpi {dpi}",
                        sys.executable,
                        "-B",
                        __file__,
                        args.studio,
                        args.fixture,
                        folder,
                        "--private-dpi",
                        str(dpi),
                    ]
                    + (["--light"] if theme == "light" else []),
                    check=True,
                )
        sys.exit(0)
    scale = (args.private_dpi or 96) // 96
    if args.private_dpi:
        subprocess.run(
            ["xrdb", "-retain", "-merge"], input=f"Xft.dpi: {args.private_dpi}\n", text=True, check=True
        )
        # Some Xvfb versions start with a smaller RandR output inside the framebuffer.
        subprocess.run(["xdotool", "mousemove", "2999", "1999"], check=True)
        if "x:2999 y:1999 " not in subprocess.check_output(["xdotool", "getmouselocation"], text=True):
            subprocess.run(
                [
                    "xrandr",
                    "--newmode",
                    "studio",
                    "400",
                    "3000",
                    "3064",
                    "3128",
                    "3224",
                    "2000",
                    "2003",
                    "2008",
                    "2080",
                ],
                check=True,
            )
            subprocess.run(["xrandr", "--addmode", "screen", "studio"], check=True)
            subprocess.run(["xrandr", "--output", "screen", "--mode", "studio"], check=True)
    for large in (False, True):
        with tempfile.TemporaryDirectory(prefix="studio-navigation-") as directory:
            exercise(
                args.studio,
                args.fixture,
                Path(directory),
                large,
                args.output,
                scale,
                args.light,
                args.private_dpi == 96 and not args.light,
            )
