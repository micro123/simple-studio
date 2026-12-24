"""Drive authorized picking and snapshot-local navigation on isolated X11 windows."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from layout_baseline import launch, snapshots, wait_for


def exercise(studio, fixture, runtime, large):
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
        xdo("windowraise", window, "windowfocus", window, "mousemove", "--window", window, x, y, "click", 1)

    def key(window, *keys):
        xdo("windowraise", window, "windowfocus", window, "key", *keys)

    def expect(pattern):
        nonlocal offset
        match = wait_for(ui, lambda: re.search(pattern, log.read_text()[offset:]), log)
        offset += match.end()
        return match

    def shot(name):
        if len(sys.argv) > 3:
            out = Path(sys.argv[3])
            out.mkdir(parents=True, exist_ok=True)
            xdo("mousemove", 1450, 950)
            time.sleep(0.2)
            subprocess.run(["import", "-window", native, out / (name + ".png")], env=env, check=True)

    def pick():
        def started():
            click(native, 800, 112)
            return "请在目标窗口点击控件" in log.read_text()[offset:]

        wait_for(ui, started, log)
        expect("请在目标窗口点击控件")

    def accepted(predicate):
        def check():
            values = snapshots(frames)
            if values and values[-1]["frame"] and predicate(values[-1]):
                return values[-1]

        return wait_for(target, check, frames)

    with launch([fixture, "--pick"] + (["--large"] if large else []), frames, env) as target:
        accepted(lambda s: True)
        app = xdo("search", "--onlyvisible", "--name", "^Studio layout fixture$")
        xdo("windowmove", app, 0, 0, "windowsize", app, 480, 560)
        accepted(lambda s: s["nodes"][0]["bounds"][2] == 480)
        with launch([studio, "-v", "-a", "studio.layout"], log, env) as ui:
            expect("已读取 1 个窗口")
            native = xdo("search", "--onlyvisible", "--name", "^Simple Studio$")
            xdo("windowmove", native, 0, 0)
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
                key(app, "F6")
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
                key(app, "F7")
                accepted(lambda s: any(n["name"] == "A3" and n["node"] != 11 for n in s["nodes"]))
                key(native, "F5")
                expect("原选择已失效")
                shot("replaced")
                pick()
                click(app, 185, 440)
                expect("node=14 parent=13 .*无法判断文字是否完整")
                expect("已读取")
                shot("long-text")
                xdo("windowsize", native, 850, 550)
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


if __name__ == "__main__":
    for large in (False, True):
        with tempfile.TemporaryDirectory(prefix="studio-navigation-") as directory:
            exercise(sys.argv[1], sys.argv[2], Path(directory), large)
