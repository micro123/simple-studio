"""Exercise real Studio shortcuts on a private Niri compositor inside Xvfb."""

from contextlib import ExitStack
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

from PIL import Image, ImageChops

binary = Path(sys.argv[1]).resolve()
source = Path(sys.argv[2]).resolve()
screenshot = Path(sys.argv[3]) if len(sys.argv) > 3 else None
sys.path.insert(0, str(source / "tests/platform_tests"))
from x11_test_display import isolated_display


def wait(condition, name):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        result = condition()
        if result:
            return result
        time.sleep(0.08)
    raise TimeoutError(name)


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(4)
        except sp.TimeoutExpired:
            process.kill()
            process.wait()


with tempfile.TemporaryDirectory(prefix="studio-window-") as tmp, isolated_display(
    sys.stderr, "1440x900"
) as host, ExitStack() as stack:
    folder = Path(tmp)
    for key in list(host):
        if key.startswith(
            (
                "OPENAI_",
                "STUDIO_",
                "SIMPLE_AGENT_",
                "NIRI_",
                "XDG_ACTIVATION",
                "WAYLAND_DEBUG",
            )
        ):
            del host[key]
    host.update(
        HOME=tmp,
        XDG_RUNTIME_DIR=tmp,
        XDG_CONFIG_HOME=tmp,
        XDG_DATA_HOME=tmp,
        XDG_STATE_HOME=tmp,
        XDG_CACHE_HOME=tmp,
        DBUS_SESSION_BUS_ADDRESS="unix:path=" + tmp + "/no-bus",
        GSK_RENDERER="cairo",
        GTK_A11Y="none",
        BROWSER="/bin/true %s",
        OPENAI_BASE_URL="http://127.0.0.1:1/v1",
        LC_ALL="C.UTF-8",
    )

    # Xvfb has no window manager. Check the X11 hint directly.
    def x(*args):
        return sp.run(
            ["xdotool", *map(str, args)], env=host, text=True, capture_output=True
        ).stdout.strip()

    xowner = sp.Popen([binary], env=host, cwd=tmp)
    stack.callback(stop, xowner)
    xid = wait(
        lambda: x("search", "--onlyvisible", "--pid", xowner.pid), "X11 parent"
    ).splitlines()[0]
    x("windowfocus", xid, "key", "ctrl+alt+h")
    xguest = wait(
        lambda: x("search", "--onlyvisible", "--name", "^Studio 助手$"), "X11 assistant"
    ).splitlines()[0]
    hint = sp.check_output(
        ["xprop", "-id", xguest, "WM_TRANSIENT_FOR"], env=host, text=True
    )
    assert int(hint.split()[-1], 16) == int(xid)
    # Simulate a disappearing host without a WM or a graceful close handshake.
    xowner.terminate()
    xowner.wait(6)
    wait(
        lambda: not list(folder.rglob("active.json"))
        and not x("search", "--onlyvisible", "--name", "^Studio 助手$"),
        "X11 shutdown",
    )
    print("PASS X11 Studio transient hint and cleanup")
    config = folder / "test.kdl"
    config.write_text("animations { off; }\nhotkey-overlay { skip-at-startup; }\n")
    compositor = sp.Popen(["niri", "-c", config], env=host)
    stack.callback(stop, compositor)

    def socket(pattern):
        return wait(
            lambda: next((p for p in folder.glob(pattern) if p.is_socket()), None),
            pattern,
        )

    env = dict(
        host,
        NIRI_SOCKET=str(socket("niri.*.sock")),
        WAYLAND_DISPLAY=socket("wayland-*").name,
        XDG_SESSION_TYPE="wayland",
        LIBSIMPLE_PLATFORM_BACKEND="wayland",
    )

    def windows():
        return json.loads(
            sp.check_output(["niri", "msg", "--json", "windows"], env=env)
        )

    def action(*args):
        sp.run(["niri", "msg", "action", *map(str, args)], env=env, check=True)

    def key(value):
        sp.run(
            [
                "xdotool",
                "search",
                "--onlyvisible",
                "--name",
                "niri",
                "windowfocus",
                "mousemove",
                "3",
                "3",
                "key",
                value,
            ],
            env=host,
            check=True,
        )

    def assistant():
        return next(
            (w for w in windows() if w["app_id"] == "org.libsimple.Studio.Assistant"),
            None,
        )

    def ask():
        action("focus-window", "--id", parent["id"])
        wait(
            lambda: any(w["pid"] == owner.pid and w["is_focused"] for w in windows()),
            "owner focus",
        )
        key("ctrl+alt+h")
        child = wait(
            lambda: (w if (w := assistant()) and w["is_focused"] else None),
            "assistant focus",
        )
        assert child["workspace_id"] == parent["workspace_id"] and child["is_floating"]
        return child

    owner = sp.Popen([binary], env=env, cwd=tmp)
    stack.callback(stop, owner)
    parent = wait(
        lambda: next((w for w in windows() if w["pid"] == owner.pid), None),
        "Studio startup",
    )
    child = ask()

    def capture():
        target = folder / "assistant.png"
        target.unlink(missing_ok=True)
        action("screenshot-window", "--id", child["id"], "--path", target)
        wait(target.exists, "screen capture")
        try:
            with Image.open(target) as image:
                gray = image.convert("L")
                # The loading placeholder already paints the sidebar and composer.
                # Wait for the project breadcrumb in the conversation header too.
                header = gray.crop((310, 60, 650, 98)).histogram()
                body = gray.crop(
                    (40, 95, image.width - 40, image.height - 40)
                ).histogram()
                if (
                    sum(header[:120]) > 50
                    and sum(header[160:]) > 50
                    and sum(body[:100]) > 1000
                    and sum(body[160:]) > 1000
                ):
                    return image.convert("RGB")
        except OSError:
            return False

    page = wait(capture, "Studio page")
    if screenshot:
        page.save(screenshot)
    assert ask()["id"] == child["id"]
    assert len([w for w in windows() if w["app_id"] == child["app_id"]]) == 1
    action("close-window", "--id", child["id"])
    wait(
        lambda: not assistant() and not list(folder.rglob("active.json")), "guest close"
    )
    assert ask()["id"] != child["id"]
    action("close-window", "--id", parent["id"])
    assert owner.wait(10) == 0
    wait(
        lambda: not assistant() and not list(folder.rglob("active.json")), "owner close"
    )
    print("PASS Studio shortcut, pixels, focus, reuse, recreation and owner shutdown")

    project = folder / "Counter"
    project.mkdir()
    sample = Path(__file__).resolve().parents[1] / "examples/counter/Main.gui"
    (project / "Main.gui").write_bytes(sample.read_bytes())
    owner = sp.Popen(
        [binary, "--project", project, "--entry", "Main.gui", "--light"],
        env=env,
        cwd=tmp,
    )
    stack.callback(stop, owner)
    parent = wait(
        lambda: next((w for w in windows() if w["pid"] == owner.pid), None),
        "project startup",
    )
    child = ask()
    if screenshot:
        screenshot = screenshot.with_name(screenshot.stem + "-project.png")
    page = wait(capture, "project page")
    if screenshot:
        page.save(screenshot)

    # Select a suggested question with the mouse. Never submit it to a model.
    layout = child["layout"]
    left, top = layout["tile_pos_in_workspace_view"]
    dx, dy = layout["window_offset_in_tile"]

    def click(x, y, button):
        sp.run(
            [
                "xdotool",
                "mousemove",
                str(round(left + dx + x)),
                str(round(top + dy + y)),
                "click",
                str(button),
            ],
            env=host,
            check=True,
        )

    def changed(before, box):
        after = capture()
        if after:
            delta = ImageChops.difference(before.crop(box), after.crop(box))
            if sum(delta.convert("L").histogram()[30:]) > 200:
                return after

    click(440, 355, 1)
    draft = wait(lambda: changed(page, (320, 510, 720, 560)), "suggested question")
    sp.run(["xdotool", "key", "--repeat", "10", "shift+Return"], env=host, check=True)
    sp.run(["xdotool", "type", "last line"], env=host, check=True)
    expanded = wait(lambda: changed(draft, (300, 345, 900, 460)), "multiline draft")
    click(490, 490, 4)
    scrolled = wait(lambda: changed(expanded, (320, 420, 720, 590)), "draft scroll")
    if screenshot:
        scrolled.save(screenshot.with_name(screenshot.stem + "-draft.png"))
    print("PASS mouse, suggested question, multiline input and scroll")
    action("close-window", "--id", parent["id"])
    assert owner.wait(10) == 0
    wait(
        lambda: not assistant() and not list(folder.rglob("active.json")),
        "project close",
    )
    print("PASS project assistant and shutdown")
