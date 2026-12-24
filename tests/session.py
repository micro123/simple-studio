"""Exercise the actual X11 windows on a private display. No desktop automation endpoint in Studio."""
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import tempfile
import time


def exercise(studio, fixture, directory):
    env = dict(os.environ, XDG_RUNTIME_DIR=str(directory), XDG_SESSION_TYPE="x11")
    env["LIBSIMPLE_PLATFORM_BACKEND"] = "x11"
    env["XMODIFIERS"] = "@im=none"
    env.pop("WAYLAND_DISPLAY", None)
    env.pop("WAYLAND_SOCKET", None)
    env.pop("LD_LIBRARY_PATH", None)
    processes = []
    log = directory / "studio.log"
    offset = 0

    def start(command, output):
        with output.open("w") as stream:
            child = subprocess.Popen(command, env=env, stdout=stream, stderr=subprocess.STDOUT)
        processes.append(child)
        return child

    def wait_for(predicate, process, output, timeout=7):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and process.poll() is None:
            value = predicate()
            if value:
                return value
            time.sleep(0.03)
        raise RuntimeError(f"State not reached, process status {process.poll()}\n{output.read_text()}")

    def target():
        path = directory / "target.log"
        child = start([fixture], path)
        wait_for(lambda: "ready" in path.read_text(), child, path)
        return child

    def expect(pattern, timeout=7):
        nonlocal offset
        match = wait_for(lambda: re.search(pattern, log.read_text()[offset:]), ui, log, timeout)
        offset += match.end()
        return match

    def xdo(*args):
        return subprocess.check_output(["xdotool", *map(str, args)], env=env, text=True).strip()

    def click(x, y):
        xdo("windowraise", window, "windowfocus", window, "mousemove", "--window", window, x, y, "click", 1)

    def capture(name):
        if len(sys.argv) > 3:
            folder = Path(sys.argv[3])
            folder.mkdir(parents=True, exist_ok=True)
            time.sleep(0.2)
            subprocess.run(["import", "-window", window, folder / f"{name}.png"], env=env, check=True)

    try:
        ui = start([studio, "--verbose", "--application", "studio.fixture"], log)
        expect("连接失败")
        window = xdo("search", "--onlyvisible", "--name", "^Simple Studio$").splitlines()[-1]
        xdo("windowmove", window, 0, 0)
        capture("unavailable")
        peer = target()
        click(895, 112)
        root = expect(r"node=(\d+) parent=0").group(1)
        expect("已读取 2 个窗口，当前窗口 4 个节点")
        # TreeView reads its virtual rows asynchronously. Wait for a real child hit.
        def select_child():
            click(165, 268)
            return re.search(rf"node=\d+ parent={root}\b", log.read_text()[offset:])
        wait_for(select_child, ui, log)
        expect(rf"node=\d+ parent={root}\b")
        xdo("mousemove", "--window", window, 380, 400)
        capture("child")
        click(800, 112)
        expect("目标未授权拾取")
        click(803, 35)
        expect("目标未开放布局追踪")
        capture("denied")
        click(650, 35)
        expect("未启用描边")
        click(650, 35)
        expect("已停止输入采集")
        click(385, 184)
        xdo("key", "Down", "Return")
        expect("已读取 2 个窗口，当前窗口 1 个节点")
        capture("second")
        click(991, 112)
        expect("已断开连接")
        capture("disconnected")
        click(895, 112)
        expect("已读取 2 个窗口，当前窗口 4 个节点")
        peer.send_signal(signal.SIGSTOP)
        click(495, 185)
        expect("正在读取目标")
        click(991, 112)
        expect("已取消", timeout=3)
        peer.send_signal(signal.SIGCONT)
        click(895, 112)
        expect("已读取 2 个窗口，当前窗口 4 个节点")
        peer.terminate()
        peer.wait(timeout=4)
        click(495, 185)
        expect("读取失败，连接已断开")
        capture("lost")
        peer = target()
        click(895, 112)
        expect("已读取 2 个窗口，当前窗口 4 个节点")
        xdo("windowsize", window, 850, 550)
        capture("minimum")
        assert "Private fixture text" not in log.read_text()
        xdo("key", "F5")
        expect("已读取 2 个窗口，当前窗口 4 个节点")
        xdo("key", "ctrl+q")
        assert ui.wait(timeout=5) == 0 and peer.poll() is None
    finally:
        for child in reversed(processes):
            if child.poll() is None:
                child.kill()
            child.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="studio-") as runtime:
        exercise(sys.argv[1], sys.argv[2], Path(runtime))
