"""Exercise D3 with native X11 events, separately observing the fixture's actual state."""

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

    def actual(pattern):
        return wait_for(target, lambda: re.search(pattern, frames.read_text().splitlines()[-1]), frames)

    def shot(window, name):
        if args.output:
            args.output.mkdir(exist_ok=True, parents=True)
            time.sleep(0.22)
            subprocess.run(["import", "-window", window, args.output / (name + ".png")], env=env, check=True)

    def pick(y, expected):
        click(native, 800, 112)
        expect("请在目标窗口点击控件")
        time.sleep(0.18)
        click(app, 140, y)
        expect(expected)
        expect("已读取")

    def start(mouse=False):
        if mouse:
            click(native, 650, 35)
        else:
            key(native, "F9")
        expect("正在记录目标窗口输入。蓝色")
        expect(r"input session=\d+ frame=\d+")
        actual("running=true")

    def stop():
        key(native, "F9")
        expect("输入追踪  ·  会话")
        expect("已停止输入采集")
        actual("running=false")

    with launch([args.fixture], frames, env) as target:
        wait_for(target, lambda: "running=false" in frames.read_text(), frames)
        app = xdo("search", "--onlyvisible", "--name", "^Studio input fixture$")
        xdo("windowmove", app, 0, 0)
        shot(app, "fixture")
        with launch(
            [args.studio, "-v", "-a", "studio.input"] + (["--light"] if args.light else []), log, env
        ) as ui:
            expect("已读取 1 个窗口")
            native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
            xdo("windowmove", native, 0, 0)
            assert f"Geometry: {1060*scale}x{810*scale}" in xdo("getwindowgeometry", native)
            time.sleep(0.35)
            pick(88, "node=3 parent=1")
            start(True)
            shot(native, "recording")
            key(app, "F6")
            actual("overlay=true")
            shot(app, "overlay")
            click(app, 140, 88)
            wait_for(target, lambda: "cover=1" in frames.read_text(), frames)
            assert "save=" not in frames.read_text()
            stop()
            assert re.search(r"浮层 #\d+ 收到点击，当前选中 #3\b", log.read_text()), log.read_text()[-1500:]
            assert "捕获  #" in log.read_text()
            shot(native, "blocked")
            start()
            click(app, 140, 88)
            point = wait_for(target, lambda: re.search(r"inner=(\d+),(\d+)", frames.read_text()), frames)
            x, y = map(int, point.groups())
            shot(app, "nested")
            click(app, x, y)
            wait_for(target, lambda: "inner-click" in frames.read_text(), frames)
            stop()
            trace = log.read_text().rsplit("输入追踪  ·  会话", 1)[1]
            assert "锚点所属浮层" in trace and "命中点在绘制区域外" in trace and "接收位置" in trace, trace
            shot(native, "transformed")
            click(app, x, y)
            wait_for(target, lambda: frames.read_text().count("inner-click") == 2, frames)
            key(app, "Escape")
            time.sleep(0.2)
            key(app, "Escape")
            actual("overlay=false")
            click(app, 140, 88)
            wait_for(target, lambda: "save=1" in frames.read_text(), frames)
            pick(190, "node=5 parent=4")
            start()
            xdo("windowraise", app, "windowfocus", app)
            shot(app, "bounds")
            click(app, 140, 190, 4)
            actual("value=100 scroll=64")
            click(app, 140, 190, 4)
            actual("value=100 scroll=32")
            stop()
            trace = log.read_text().rsplit("输入追踪  ·  会话", 1)[1]
            assert "滚轮由 #4 接手，原目标 #5" in trace, trace
            assert re.search(r"Slider #5  ·  未消费\s+\d+  Scroll #4  ·  已消费", trace), trace
            assert "Slider #5  ·  已消费" in trace and trace.count("滚轮位移") == 2, trace
            assert "裁剪 #5" in trace and "裁剪 #4" in trace, trace
            shot(native, "wheel")
            xdo("windowraise", app, "windowfocus", app)
            shot(app, "clean")
            click(app, 140, 200, 4)
            actual("value=100 scroll=0 running=false")
            start()
            key(app, "F7")
            actual("running=true records=512")
            stop()
            assert re.search(r"512 条交付  ·  不完整，丢失 [1-9]\d* 条", log.read_text())
            shot(native, "incomplete")
            start()
            click(native, 990, 112)
            expect("已断开连接")
            actual("running=false")
            key(native, "ctrl+q")
            assert ui.wait(timeout=5) == 0 and target.poll() is None
            if args.output:
                (args.output / "studio.log").write_text(log.read_text())
                (args.output / "target.log").write_text(frames.read_text())


if __name__ == "__main__":
    args = parse_args()
    with tempfile.TemporaryDirectory(prefix="studio-input-") as directory:
        exercise(args, Path(directory))
