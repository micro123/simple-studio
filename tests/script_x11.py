"""Exercise the source-built host through real X11 input and rendered pixels."""

from contextlib import contextmanager
import ctypes as c
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time

from PIL import ImageGrab
from layout_baseline import launch, wait_for

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


def close_window(window):
    # Send the same WM_DELETE_WINDOW message as a window manager on bare Xvfb.
    x = c.CDLL("libX11.so.6")
    x.XOpenDisplay.restype = c.c_void_p
    display = c.c_void_p(x.XOpenDisplay(None))

    def atom(name):
        return x.XInternAtom(display, name, 0)

    event = (c.c_long * 24)(
        33,
        0,
        1,
        display.value,
        int(window),
        atom(b"WM_PROTOCOLS"),
        32,
        atom(b"WM_DELETE_WINDOW"),
        0,
    )
    x.XSendEvent(display, int(window), 0, 0, c.byref(event))
    x.XSync(display, 0)
    x.XCloseDisplay(display)


def xdo(*args):
    return sp.check_output(["xdotool", *map(str, args)], text=True, timeout=5).strip()


@contextmanager
def session(project):
    log = project / "run.log"
    with launch(
        [host, project, "--renderer", "software", "--backend", "x11"], log, env
    ) as process:
        title = json.loads((project / "app.json").read_text())["windows"][0]["title"]

        def visible():
            return sp.run(
                ["xdotool", "search", "--onlyvisible", "--name", "^" + title + "$"],
                capture_output=True,
                text=True,
            ).stdout.strip()

        window = wait_for(process, visible, log)
        xdo("windowmove", window, 0, 0, "windowfocus", window, "mousemove", 700, 700)

        def click(x, y):
            xdo("mousemove", "--window", window, x, y, "click", 1)

        def pixels(rect):
            return ImageGrab.grab(rect, xdisplay=os.environ["DISPLAY"]).tobytes()

        def changed(rect, before):
            def update():
                value = pixels(rect)
                return value if value != before else None

            return wait_for(process, update, log)

        time.sleep(0.12)
        yield click, pixels, changed
        close_window(window)
        assert process.wait(timeout=6) == 0, log.read_text()


def run_counter(root, name):
    project = shutil.copytree(EXAMPLES / "counter", root / name)
    manifest = project / "app.json"
    app = json.loads(manifest.read_text())
    app["script"]["entry"] = name
    if name == "mixed.lua":
        shutil.copy(plugin, project)
        app["module"] = {"file": plugin.name}
        app["script"]["services"] = ["counter.math"]
        assets = json.loads((project / "assets.json").read_text())
        for file in (plugin.name, name):
            assets["files"].append({"source": file, "path": file})
        (project / "assets.json").write_text(json.dumps(assets))
    manifest.write_text(json.dumps(app))
    count = (22, 59, 75, 104)
    phase = (23, 165, 220, 192)
    with session(project) as (click, pixels, changed):
        zero = pixels(count)
        start = pixels(phase)
        if name != "mixed.lua":
            changed(phase, start)
        click(92, 135)
        one = changed(count, zero)
        if name == "mixed.lua":
            changed(phase, start)
        click(92, 135)
        assert changed(count, one) != zero
    with session(project) as (_, pixels, _):
        assert pixels(count) == zero
    if name == "mixed.lua":
        app["script"]["services"] = ["missing.service"]
        manifest.write_text(json.dumps(app))
        expected = "missing.service"
    else:
        (project / name).write_text("invalid !")
        expected = name
    result = sp.run(
        [host, project, "--renderer", "software", "--backend", "x11", "--frames", "2"],
        env=env,
        capture_output=True,
        text=True,
        timeout=15,
    )
    assert result.returncode and expected in result.stderr, result


def run_ledger(root):
    project = shutil.copytree(EXAMPLES / "ledger", root / "ledger")
    with session(project) as (click, pixels, changed):
        amount = (23, 323, 79, 345)
        message = (20, 355, 340, 385)
        rows = (22, 108, 330, 236)

        def enter(text):
            click(75, 330)
            xdo("key", "--delay", 60, "ctrl+a")
            xdo("type", "--delay", 50, "--", text)
            time.sleep(0.1)
            xdo("key", "Return")

        initial = pixels(rows)
        editing = pixels(message)
        before = pixels(amount)
        enter("abc")
        invalid = changed(message, editing)
        assert pixels(amount) != before and pixels(rows) == initial
        enter("-245")
        changed(message, invalid)
        edited = changed(rows, initial)
        click(62, 80)
        added = changed(rows, edited)
        click(385, 207)
        assert changed(rows, added) == edited
        click(301, 79)
        changed(rows, edited)
        last = pixels(message)
        click(57, 415)
        loading = changed(message, last)
        click(370, 415)
        cancelled = changed(message, loading)
        click(230, 415)
        changed(message, cancelled)
        failed = changed(message, loading)
        assert failed != cancelled
        click(57, 415)
        assert changed(message, failed) == loading
        # Closing with the query pending must not deliver to a retired page.


if __name__ == "__main__":
    host, plugin = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="studio-script-") as directory:
        env = dict(
            os.environ,
            TMPDIR=directory,
            XDG_RUNTIME_DIR=directory,
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
        )
        for name in ("counter.lua", "counter.py", "mixed.lua"):
            print("X11", name, flush=True)
            run_counter(Path(directory), name)
        run_ledger(Path(directory))
