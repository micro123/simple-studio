"""Drive Studio and its script host on a private native Wayland desktop."""

from contextlib import ExitStack, contextmanager
import argparse
import io
import json
import os
from pathlib import Path
import select
import shutil
import sqlite3
import subprocess as sp
import sys
import tempfile
import time

from PIL import Image
from layout_baseline import launch, wait_for
from live_center import exercise_wayland, launch_center, atomic

# Linux evdev codes for libsimple_native_input_driver.
KEYS = dict(
    ctrl=29,
    shift=42,
    home=102,
    end=107,
    space=57,
    enter=28,
    f9=67,
    a=30,
    c=46,
    h=35,
    i=23,
    l=38,
    n=49,
    o=24,
    p=25,
    q=16,
    s=31,
    v=47,
    z=44,
)
ROOT = Path(__file__).resolve().parents[1]


class Desktop:
    def __init__(self, root, env, stack, driver):
        self.root, self.env, self.stack, self.driver = root, env, stack, driver
        self.inputs = {}
        self.on(1)

    def run(self, *args):
        return sp.check_output(args, env=self.env, timeout=8)

    def msg(self, *args):
        return json.loads(self.run("swaymsg", "-r", *args))

    def on(self, num):
        self.output = f"HEADLESS-{num}"
        if num in self.inputs:
            self.keys = self.inputs[num]
            return
        p = sp.Popen(
            [self.driver, self.output, "1440", "900"],
            stdin=sp.PIPE,
            stdout=sp.PIPE,
            text=True,
            env=self.env,
        )
        self.stack.enter_context(p)
        self.stack.callback(p.terminate)
        self.keys = self.inputs[num] = p
        self.reply("ready")

    def reply(self, want):
        assert (
            select.select([self.keys.stdout], [], [], 5)[0]
            and self.keys.stdout.readline().strip() == want
        )

    def send(self, *events):
        for event in events:
            print(event, file=self.keys.stdin, flush=True)
            self.reply("ok")
            time.sleep(0.07)

    def key(self, shortcut):
        codes = [KEYS[key] for key in shortcut.split("+")]
        self.send(
            *(f"keydown {c}" for c in codes[:-1]),
            f"key {codes[-1]}",
            *(f"keyup {c}" for c in reversed(codes[:-1])),
        )

    def move(self, x, y):
        self.send(f"move {self.rect['x']%1440+x} {self.rect['y']+y}")

    def click(self, x, y):
        self.move(x, y)
        self.send("down", "up")

    def windows(self):
        def walk(n):
            if n.get("pid"):
                yield n
            for child in n["nodes"] + n["floating_nodes"]:
                yield from walk(child)

        return list(walk(self.msg("-t", "get_tree")))

    def focus(self, p):
        def read():
            for w in self.windows():
                if w["focused"] and w["pid"] == p.pid:
                    assert w["shell"] == "xdg_shell"
                    return w["rect"]

        self.rect = wait_for(p, read, self.root / "app.log")

    def change_output(self, p, num, scale):
        log = self.root / "app.log"
        offset = log.stat().st_size
        self.msg(f"move container to output HEADLESS-{num}")
        self.msg(f"focus output HEADLESS-{num}")
        self.on(num)
        self.focus(p)
        assert self.rect["x"] // 1440 == num - 1
        assert (self.rect["width"], self.rect["height"]) == (1080, 740)
        pixels = f"damage_buffer(0, 0, {int(1080*scale)}, {int(740*scale)})"
        wait_for(p, lambda: pixels.encode() in log.read_bytes()[offset:], log)

    def capture(self, scale):
        raw = self.run("grim", "-o", self.output, "-s", str(scale), "-")
        r = self.rect
        x, y = r["x"] % 1440, r["y"]
        return Image.open(io.BytesIO(raw)).crop(
            tuple(round(i * scale) for i in (x, y, x + r["width"], y + r["height"]))
        )

    def paste(self, text):
        sp.run(
            ["wl-copy"],
            input=text.encode(),
            env=self.env,
            stderr=sp.DEVNULL,
            check=True,
            timeout=5,
        )
        self.key("ctrl+v")

    def drag(self, x, y, end_x, end_y):
        # Let the driver deliver intermediate motions in separate frames.
        self.move(x, y)
        self.send("down")
        for i in range(1, 4):
            time.sleep(0.1)
            self.move(round(x + (end_x - x) * i / 3), round(y + (end_y - y) * i / 3))
        time.sleep(0.1)
        self.send("up")


@contextmanager
def session(root, driver):
    env = {
        k: v
        for k, v in os.environ.items()
        if not k.startswith(
            (
                "WAYLAND_",
                "XDG_",
                "DBUS_",
                "SWAY",
                "I3SOCK",
                "NIRI_",
                "DISPLAY",
                "LIBSIMPLE_PLATFORM_BACKEND",
            )
        )
    }
    for name in ("RUNTIME_DIR", "CONFIG_HOME", "CACHE_HOME", "STATE_HOME", "DATA_HOME"):
        path = root / name
        path.mkdir(mode=0o700)
        env["XDG_" + name] = str(path)
    env.pop("STUDIO_ARTIFACTS", None)
    env.update(
        GIO_USE_VFS="local",
        LC_ALL="C.UTF-8",
        HOME=str(root),
        TMPDIR=str(root),
        XDG_SESSION_TYPE="wayland",
        XDG_CURRENT_DESKTOP="gtk",
        LANG="C.UTF-8",
        WLR_BACKENDS="headless",
        WLR_HEADLESS_OUTPUTS="2",
        WLR_RENDERER="pixman",
        GDK_BACKEND="wayland",
        PYTHONDONTWRITEBYTECODE="1",
    )
    config = root / "sway.conf"
    config.write_text("""xwayland disable
default_floating_border none
for_window [app_id=".*"] floating enable, border none
output HEADLESS-1 mode 1440x900 pos 0 0 scale 1
output HEADLESS-2 mode 2880x1800 pos 1440 0 scale 2
focus output HEADLESS-1
""")
    log = root / "sway.log"
    with ExitStack() as stack:
        sway = stack.enter_context(launch(["sway", "-c", config], log, env))
        runtime = root / "RUNTIME_DIR"

        def socket(pattern):
            return wait_for(
                sway,
                lambda: next((s for s in runtime.glob(pattern) if s.is_socket()), None),
                log,
            )

        env.update(
            WAYLAND_DISPLAY=socket("wayland-*").name, SWAYSOCK=str(socket("sway-ipc*"))
        )
        bus = sp.Popen(
            ["dbus-daemon", "--session", "--nofork", "--print-address=1"],
            env=env,
            stdout=sp.PIPE,
            stderr=stack.enter_context((root / "bus.log").open("wb")),
        )
        stack.enter_context(bus)
        stack.callback(bus.terminate)
        env["DBUS_SESSION_BUS_ADDRESS"] = bus.stdout.readline().decode().strip()
        assert env["DBUS_SESSION_BUS_ADDRESS"]
        yield Desktop(root, env, stack, driver)


@contextmanager
def input_method(d):
    config = d.root / "CONFIG_HOME/fcitx5"
    config.mkdir(parents=True, exist_ok=True)
    (config / "profile").write_text(
        "[Groups/0]\nName=Studio\nDefault Layout=us\nDefaultIM=pinyin\n\n"
        "[Groups/0/Items/0]\nName=keyboard-us\n\n[Groups/0/Items/1]\nName=pinyin\n\n[GroupOrder]\n0=Studio\n"
    )
    # The compositor must know the input method before the first focus event.
    with launch(
        [
            "fcitx5",
            "-D",
            "--disable=all",
            "--enable=wayland,waylandim,dbus,pinyin,punctuation,classicui,keyboard",
        ],
        d.root / "im.log",
        d.env,
    ) as im:
        wait_for(
            im,
            lambda: b"org.fcitx.Fcitx5"
            in d.run(
                "gdbus",
                "call",
                "--session",
                "--dest",
                "org.freedesktop.DBus",
                "--object-path",
                "/org/freedesktop/DBus",
                "--method",
                "org.freedesktop.DBus.ListNames",
            ),
            d.root / "im.log",
        )
        yield im


def editor(d, p, log, page, im):
    wait_for(
        p,
        lambda: ".enter(wl_surface" in log.read_text()
        and ".release()" in log.read_text(),
        log,
    )
    d.click(450, 150)
    wait_for(p, lambda: ".enable()" in log.read_text(), log)
    d.key("ctrl+home")
    d.key("end")
    d.run("fcitx5-remote", "-o")
    wait_for(
        im, lambda: d.run("fcitx5-remote", "-n").strip() == b"pinyin", d.root / "im.log"
    )
    for key in "nihao":
        d.key(key)
    wait_for(p, lambda: '.preedit_string("ni' in log.read_text(), log)
    assert "dirty=1" not in log.read_text()
    d.key("space")
    wait_for(p, lambda: "dirty=1" in log.read_text(), log)
    d.run("fcitx5-remote", "-c")
    d.key("ctrl+s")
    wait_for(p, lambda: page.read_text().startswith("// 你好\n"), log)
    assert '.commit_string("你好")' in log.read_text()
    assert log.read_text().count(".preedit_string(") < 100
    d.paste(" · Wayland")
    d.key("ctrl+s")
    wait_for(p, lambda: page.read_text().startswith("// 你好 · Wayland\n"), log)
    d.key("ctrl+a")
    d.key("ctrl+c")
    assert d.run("wl-paste", "-n") == page.read_bytes()
    d.key("ctrl+home")
    print("PASS Chinese preedit, commit, clipboard in both directions")


def popup(d, p, log, scale, target):
    d.key("ctrl+p")
    d.paste(target)

    def positioned():
        image = d.capture(scale)

        # The search field is inside the 420 dp popup anchored at the source pane.
        # Sample both sides of its outline, including the bottom edge.
        def pixel(x, y):
            return image.getpixel((int(x * scale), int(y * scale)))

        return (
            pixel(385, 125) == pixel(793, 125) == pixel(586, 425)
            and pixel(385, 125) != pixel(798, 125)
            and pixel(385, 125) != pixel(586, 445)
            and pixel(600, 155) != pixel(600, 200)
        )

    wait_for(p, positioned, log)
    offset = log.stat().st_size
    d.click(530, 202)
    wait_for(p, lambda: f"file={target}.gui".encode() in log.read_bytes()[offset:], log)
    print(f"PASS {scale:g}x popup bounds and click -> {target}.gui")


def workbench(d, build, im):
    project = shutil.copytree(ROOT / "examples/editing", d.root / "编辑")
    page = project / "Main.gui"
    page.write_bytes(b'// \nimport "Parts.gui";\n' + page.read_bytes())
    (project / "Parts.gui").write_text(
        'component Parts { TextBlock { Text: "Parts"; } }\n'
    )
    log = d.root / "app.log"
    with launch(
        [
            build / "simple-studio",
            "--verbose",
            "--project",
            project,
            "--entry",
            "Main.gui",
        ],
        log,
        dict(d.env, WAYLAND_DEBUG="client"),
    ) as p:
        d.focus(p)
        editor(d, p, log, page, im)
        popup(d, p, log, 1, "Parts")
        d.change_output(p, 2, 2)
        popup(d, p, log, 2, "Main")
        d.key("shift+f9")
        wait_for(p, lambda: "640 × 103 dp" in log.read_text(), log)
        d.click(400, 205)
        wait_for(p, lambda: "132 × 28 dp" in log.read_text(), log)
        time.sleep(0.25)
        d.drag(472, 215, 514, 231)
        wait_for(p, lambda: "174 × 44 dp" in log.read_text(), log)
        offset = log.stat().st_size
        d.key("ctrl+z")
        wait_for(p, lambda: b"dirty=0" in log.read_bytes()[offset:], log)
        d.drag(183, 324, 392, 156)
        wait_for(p, lambda: "Button  Button1" in log.read_text(), log)
        d.key("ctrl+s")
        wait_for(p, lambda: "Button Button1" in page.read_text(), log)
        assert "Width: 132;" in page.read_text()
        print("PASS 2x resize, undo and toolbox drop")
        d.key("shift+f9")
        d.change_output(p, 1, 1)
        popup(d, p, log, 1, "Parts")
        d.msg("output HEADLESS-2 mode 2160x1350 scale 1.5")
        d.change_output(p, 2, 1.5)
        popup(d, p, log, 1.5, "Main")
        d.change_output(p, 1, 1)
        d.key("ctrl+q")
        assert p.wait(timeout=8) == 0


def picker(d, build, im):
    app = shutil.copytree(ROOT / "examples/books", d.root / "账本")
    log = d.root / "center.log"
    # Start the installed Portal on the private bus before the host probes it.
    d.run(
        "gdbus",
        "call",
        "--session",
        "--dest",
        "org.freedesktop.portal.Desktop",
        "--object-path",
        "/org/freedesktop/portal/desktop",
        "--method",
        "org.freedesktop.DBus.Properties.Get",
        "org.freedesktop.portal.FileChooser",
        "version",
    )
    with launch_center(d.root, "python", build, d.env, app) as (p, _, trace, check):
        d.focus(p)
        d.click(760, 41)
        check(liveActive="v1")

        def focused(app_id):
            return next(
                (
                    w
                    for w in d.windows()
                    if w["focused"]
                    and w["app_id"] == app_id
                    and w["shell"] == "xdg_shell"
                ),
                None,
            )

        def dialog(x):
            d.rect = wait_for(p, lambda: focused("studio.books"), log)["rect"]
            d.click(x, 467)
            d.rect = wait_for(p, lambda: focused("xdg-desktop-portal-gtk"), log)["rect"]
            time.sleep(0.25)

        # Keep the main window on output 1 and compose Chinese on the 150% output.
        main = wait_for(p, lambda: focused("studio.books"), log)
        d.rect = main["rect"]
        d.click(485, 43)
        edit = wait_for(
            p,
            lambda: next(
                (w for w in d.windows() if w["focused"] and w["name"] == "Books Edit"),
                None,
            ),
            log,
        )
        d.msg("move container to output HEADLESS-2")
        d.msg("focus output HEADLESS-2")
        d.on(2)
        d.rect = wait_for(p, lambda: focused("studio.books"), log)["rect"]
        assert d.rect["x"] >= 1440
        wait_for(
            p,
            lambda: focused("studio.books")
            and focused("studio.books")["rect"] == d.rect,
            log,
        )
        d.click(84, 118)
        d.key("ctrl+a")
        d.run("fcitx5-remote", "-o")
        wait_for(
            im,
            lambda: d.run("fcitx5-remote", "-n").strip() == b"pinyin",
            d.root / "im.log",
        )
        for key in "nihao":
            d.key(key)
        shared = app / "Notice.gui"
        atomic(shared, shared.read_text().replace("Height: 24", "Height: 25"))
        check(liveState="等待输入完成", liveActive="v1")
        d.key("space")
        check(liveActive="v2", report="draft = 你好")
        d.run("fcitx5-remote", "-c")
        assert focused("studio.books")["id"] == edit["id"]
        d.key("ctrl+a")
        d.key("ctrl+c")
        assert d.run("wl-paste", "-n").decode() == "你好"
        d.click(95, 210)
        wait_for(p, lambda: not any(w["id"] == edit["id"] for w in d.windows()), log)
        d.msg("focus output HEADLESS-1")
        d.msg('[title="Books Main"] focus')
        d.on(1)
        assert focused("studio.books")["id"] == main["id"]
        print("PASS Wayland 150% live page, preedit, commit and retained focus")

        path = d.root / "账本 导出.csv"
        dialog(120)
        rules = app / "rules.py"
        atomic(rules, rules.read_text() + "\n")
        check(liveState="等待动作结束", liveActive="v2")
        d.click(55, 22)
        wait_for(p, lambda: focused("studio.books"), log)
        check(liveActive="v3", report="选取已取消")
        assert not path.exists()
        dialog(280)
        atomic(rules, rules.read_text() + "\n")
        check(liveState="等待动作结束", liveActive="v3")
        d.key("ctrl+a")
        d.paste(str(path))
        time.sleep(0.5)
        d.key("enter")
        check(liveActive="v4", report="已导出 CSV")
        assert path.read_text(encoding="utf-8-sig").splitlines() == [
            "category,amount",
            "工资,3200",
            "日用品,-78",
        ]
        dialog(120)
        atomic(rules, rules.read_text() + "\n")
        check(liveState="等待动作结束", liveActive="v4")
        d.key("ctrl+l")
        d.paste(str(path))
        time.sleep(0.5)
        d.key("enter")
        check(liveActive="v5", report="已导入 2 条")
        with sqlite3.connect(d.root / "DATA_HOME/studio.books/books.sqlite") as db:
            assert db.execute("select count(*) from records").fetchone() == (4,)
            # Sway does not expose native modality. A visible confirmation must
            # still prevent actions on the owner, even if the compositor focuses it.
            d.msg('[title="Books Main"] focus')
            d.rect = focused("studio.books")["rect"]
            d.click(495, 170)
            check(report="window = confirm")
            confirm = wait_for(
                p,
                lambda: next(
                    (w for w in d.windows() if w["name"] == "Books Confirm"), None
                ),
                log,
            )
            atomic(rules, rules.read_text() + "\n")
            check(liveState="等待确认结束", liveActive="v5")
            d.msg('[title="Books Main"] focus')
            assert focused("studio.books")["id"] == main["id"]
            d.click(375, 43)
            d.msg('[title="Books Confirm"] focus')
            d.rect = confirm["rect"]
            d.click(100, 123)
            check(liveActive="v6")
            assert db.execute("select count(*) from records").fetchone() == (4,)
            theme = "select value from preferences where key='theme'"
            assert db.execute(theme).fetchone() == ("light",)
            d.msg('[title="Books Main"] focus')
            d.rect = focused("studio.books")["rect"]
            d.click(375, 43)
            check(report="theme    完成")
            assert db.execute(theme).fetchone() == ("dark",)
            print("PASS Wayland confirmation blocks owner until cancelled")
        db.close()
        d.msg('[app_id="studio.books"] kill')
        check(liveState="已退出")
        d.msg('[app_id="studio.project.center"] kill')
        assert p.wait(timeout=10) == 0
        print("PASS GTK Portal cancel, save, open and SQLite import")


def main():
    if not __debug__:
        raise RuntimeError("Wayland acceptance requires Python assertions")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("driver", type=Path)
    args = parser.parse_args()
    build = args.build.resolve()
    with tempfile.TemporaryDirectory(prefix="studio-wayland-") as tmp, session(
        Path(tmp), args.driver.resolve()
    ) as d:
        d.env["STUDIO_BUILD"] = str(build)
        assert {o["name"]: o["scale"] for o in d.msg("-t", "get_outputs")} == {
            "HEADLESS-1": 1,
            "HEADLESS-2": 2,
        }
        with input_method(d) as im:
            workbench(d, build, im)
            picker(d, build, im)
        exercise_wayland(d, build)
        host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host"
        for example in ("lua", "python"):
            sp.run(
                [
                    sys.executable,
                    "-B",
                    ROOT / "tools/run_example.py",
                    host,
                    example,
                    "--frames",
                    "2",
                ],
                env=d.env,
                check=True,
                timeout=15,
            )
        print("PASS Lua and Python example launchers")


if __name__ == "__main__":
    main()
