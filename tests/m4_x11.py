"""Exercise preview, live permission, script editor, SQLite windows and generated hosts."""

import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess as sp
import sys
import tempfile
import time

from PIL import ImageGrab
from layout_baseline import launch, wait_for
from project_x11 import Window
from script_x11 import close_window, xdo

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from authoring import BUILD, ROOT, Plan
from studio_project import change, HOST, build, load


def visible(name):
    return sp.run(
        ["xdotool", "search", "--onlyvisible", "--name", "^" + name + "$"],
        text=True,
        capture_output=True,
    ).stdout.strip()


def show(p, name, x=0):
    w = wait_for(p, lambda: visible(name), log)
    xdo("windowmove", w, x, 0, "windowraise", w, "windowfocus", w)
    time.sleep(0.25)
    return w


def click(w, x, y):
    xdo("windowfocus", w, "mousemove", "--window", w, x, y, "click", 1)


def pixels(box):
    return ImageGrab.grab(box, xdisplay=os.environ["DISPLAY"]).tobytes()


def preview(tmp):
    project = tmp / "live"
    project.mkdir()
    page = project / "Main.gui"
    text = 'component Main { Panel { TextBlock { Text: "Before"; } TextBox Field { Height: 52; Width: 220; Text: "A"; } } }'
    page.write_text(text)
    with launch(
        [
            BUILD / "simple-studio",
            "--verbose",
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--auto-preview",
        ],
        log,
        env,
    ) as p:
        v = Window(p, log, env)
        v.expect("预览已显示")
        win = show(p, "Simple Studio - Preview / Main", 900)
        click(win, 40, 45)
        xdo("key", "End", "b", "shift+Left")
        v.xdo("windowraise", v.id)
        v.click(460, 185)
        v.key("ctrl+Home", "End")
        v.xdo("type", "--delay", 35, "x")
        v.expect("保留画面 v1")
        v.key("BackSpace")
        v.expect("画面 v3")
        v.key("ctrl+Home")
        v.xdo("type", "--delay", 25, "  ")
        xdo("windowraise", win, "windowfocus", win)
        xdo("key", "End", "shift+Left")
        v.expect("画面 v5")
        v.expect("已保留控件")
        xdo("key", "c", "ctrl+a", "ctrl+c")
        time.sleep(0.12)
        data = sp.check_output(["xclip", "-selection", "clipboard", "-o"], timeout=3)
        assert data == b"Ac", data
        assert visible("Simple Studio - Preview / Main") == win
        v.key("shift+F7")
        v.expect("预览已停止")
        v.key("ctrl+s")
        v.expect("已保存")
        v.close()


def resources(tmp):
    project = tmp / "resource"
    project.mkdir()
    page = project / "Main.gui"
    page.write_text(
        'component Main { Panel { Flex: 1; Height: 180; Width: 300; Background: resource("ink"); TextBlock { Text: "Theme"; } } }'
    )
    (project / "Main.preview.json").write_text(
        json.dumps(dict(theme="theme.json", width=320, height=240))
    )
    theme = project / "theme.json"

    def apply(color):
        theme.write_text(
            json.dumps(dict(light={"ink": color}, dark={"ink": color}, assets={}))
        )

    apply("#aa2233")
    with launch(
        [
            BUILD / "simple-studio",
            "--verbose",
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--auto-preview",
        ],
        log,
        env,
    ) as p:
        v = Window(p, log, env)
        v.expect("预览已显示")
        win = show(p, "Simple Studio - Preview / Main", 1100)

        def color():
            return pixels((1130, 30, 1131, 31))[:3]

        old = color()
        assert old == bytes.fromhex("aa2233")
        theme.write_text("{")
        v.expect("源码 v2    画面 v1    ")
        v.expect("预览配置需要有效的 JSON 对象")
        assert color() == old
        apply("#2266bb")
        v.expect("资源已更新 · 已保留控件")
        wait_for(p, lambda: color() == bytes.fromhex("2266bb"), log)
        assert visible("Simple Studio - Preview / Main") == win
        v.key("shift+F7")
        v.expect("预览已停止")
        v.close()


def custom(tmp):
    project = shutil.copytree(ROOT / "examples/preview-project", tmp / "custom")
    host = shutil.copy2(BUILD / "studio-level-preview", tmp / "level")
    with launch(
        [
            BUILD / "simple-studio",
            "--verbose",
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--preview-host",
            host,
            "--auto-preview",
        ],
        log,
        env,
    ) as p:
        v = Window(p, log, env)
        v.expect("预览已显示")

        def pid():
            return re.findall(r"preview_pid=(\d+)", log.read_text())[-1]

        old = pid()
        host.touch()
        v.expect("正在启动预览")
        v.expect("预览已显示")
        assert pid() != old
        v.key("shift+F7")
        v.expect("预览已停止")
        v.key("ctrl+shift+e")
        v.expect("项目与源码工具")
        center = show(p, "Simple Studio - Projects")
        close_window(center)
        wait_for(p, lambda: not visible("Simple Studio - Projects"), log)
        v.close()


def permission(tmp):
    project = shutil.copytree(ROOT / "examples/counter", tmp / "counter")
    args = [
        HOST,
        project,
        "--renderer",
        "software",
        "--backend",
        "x11",
        "--watch-pages",
    ]
    refused = sp.run(args, env=env, timeout=12, capture_output=True)
    assert refused.returncode and b".studio-live" in refused.stderr
    grant = project / ".studio-live"
    grant.touch()
    page = project / "Main.gui"
    text = page.read_text()
    with launch(args, log, env) as p:
        win = show(p, "Studio Counter")

        def heading():
            return pixels((24, 24, 245, 52))

        a = heading()
        page.write_text(text.replace("Counter", "New version"))
        wait_for(p, lambda: heading() != a, log)
        b = heading()
        grant.unlink()
        wait_for(p, lambda: "revoked" in log.read_text(), log)
        page.write_text(text)
        time.sleep(0.5)
        assert heading() == b
        close_window(win)
        assert p.wait(timeout=7) == 0


def hot_reload(tmp):
    for ext in ("lua", "py"):
        project = shutil.copytree(ROOT / "examples/counter", tmp / f"reload-{ext}")
        manifest = project / "app.json"
        config = json.loads(manifest.read_bytes())
        config["script"]["entry"] = f"counter.{ext}"
        manifest.write_text(json.dumps(config))
        entry = project / config["script"]["entry"]
        original = entry.read_text()
        args = [
            HOST,
            project,
            "--renderer",
            "software",
            "--backend",
            "x11",
            "--watch-pages",
            "--watch-script",
            "--diagnostics",
            "--observe",
            "count",
        ]
        refused = sp.run(args, env=env, timeout=12, capture_output=True)
        assert refused.returncode and b".studio-live" in refused.stderr
        grant = project / ".studio-live"
        grant.touch()
        with launch(args, log, env) as p:
            win = show(p, "Studio Counter")

            def expect(message):
                wait_for(p, lambda: message in log.read_text(), log)

            def increment(count):
                click(win, 100, 143)
                expect(f'"name":"count","value":{count}}}')

            increment(1)
            entry.write_text("this is broken (")
            expect("Live script rejected")
            increment(2)
            entry.write_text(original.replace("+ 1", "+ 5").replace("+= 1", "+= 5"))

            # The new script can be ready before its replacement page accepts input.
            def mounted():
                _, updated, trace = log.read_text().partition("Live script updated")
                return updated and "Main.gui v1 replaced" in trace

            wait_for(p, mounted, log)
            increment(7)
            grant.unlink()
            expect("Live pages revoked")
            entry.write_text(original)
            time.sleep(0.6)
            increment(12)
            close_window(win)
            assert p.wait(timeout=8) == 0


def books(tmp):
    project = tmp / "ledger"
    change(Plan(project), "new", ["python", "ledger"]).apply()
    db = (
        tmp
        / json.loads((project / "app.json").read_text())["applicationId"]
        / "books.sqlite"
    )

    def records():
        with sqlite3.connect(db) as conn:
            return conn.execute(
                "select category,amount from records order by id"
            ).fetchall()

    args = [
        HOST,
        project,
        "--preferences",
        tmp / "theme.conf",
        "--renderer",
        "software",
        "--backend",
        "x11",
    ]
    with launch(args, log, env) as p:
        main = show(p, "Books Main")
        assert not visible("Books Edit")
        click(main, 485, 43)
        edit = show(p, "Books Edit", 620)
        click(edit, 78, 118)
        xdo("key", "--delay", 70, "ctrl+a")
        xdo("type", "--delay", 65, "Food,-123")
        click(edit, 310, 210)
        wait_for(p, lambda: not visible("Books Edit"), log)
        assert records()[-1] == ("Food", -123), records()
        click(main, 88, 169)
        edit = show(p, "Books Edit", 620)
        click(edit, 110, 117)
        xdo("key", "End", "4")
        click(edit, 86, 211)
        wait_for(p, lambda: not visible("Books Edit"), log)
        assert records()[-1] == ("Food", -123)
        click(main, 495, 170)
        dialog = show(p, "Books Confirm", 620)
        click(dialog, 76, 123)
        wait_for(p, lambda: not visible("Books Confirm"), log)
        assert len(records()) == 3
        click(main, 495, 170)
        dialog = show(p, "Books Confirm", 620)
        click(dialog, 318, 123)
        wait_for(p, lambda: len(records()) == 2, log)
        click(main, 372, 45)
        wait_for(
            p,
            lambda: (
                sqlite3.connect(db).execute("select value from preferences").fetchone()
                == ("dark",)
            ),
            log,
        )
        wait_for(p, lambda: (tmp / "theme.conf").read_text() == "dark", log)
        close_window(main)
        assert p.wait(timeout=8) == 0
    with launch(args, log, env) as p:
        main = show(p, "Books Main")
        assert len(records()) == 2 and pixels((15, 15, 16, 16))[0] < 60
        close_window(main)
        assert p.wait(timeout=8) == 0


def center(tmp):
    project = tmp / "python"
    change(Plan(project), "new", ["python", "blank"]).apply()
    originals = {f: f.read_bytes() for f in project.iterdir() if f.is_file()}
    with launch(
        [
            sys.executable,
            "-B",
            ROOT / "tools/studio_project.py",
            "center",
            project,
            "--button",
            "Another",
        ],
        log,
        env,
    ) as p:
        main = show(p, "Simple Studio - Projects")
        click(main, 884, 173)
        time.sleep(0.65)
        click(main, 880, 573)
        editor = show(p, "Studio Script - model.py")
        assert b"def handle_Another" in (project / "model.py").read_bytes()
        model = project / "model.py"
        generated = model.read_bytes()
        xdo("key", "End", "space", "ctrl+s")
        wait_for(p, lambda: b"pass \n" in model.read_bytes(), log)
        xdo("key", "ctrl+z", "ctrl+s")
        wait_for(p, lambda: model.read_bytes() == generated, log)
        xdo("key", "ctrl+shift+q")
        wait_for(p, lambda: not visible("Studio Script - model.py"), log)
        click(main, 769, 575)
        wait_for(p, lambda: all(f.read_bytes() == v for f, v in originals.items()), log)
        close_window(main)
        assert p.wait(timeout=8) == 0


def generated(tmp):
    tool = [sys.executable, "-B", ROOT / "tools/studio_project.py"]
    for kind in ("lua", "python", "mixed", "native"):
        project = tmp / ("app " + kind)
        change(Plan(project), "new", [kind, "dashboard"]).apply()
        if kind in ("lua", "python"):
            change(Plan(project), "event", ["Another", "pressed"]).apply()
            sp.run(
                tool + ["run", project, "--frames", "3"],
                env=env,
                check=True,
                timeout=15,
            )
            if kind == "python":
                change(Plan(project), "add-native", []).apply()
                sp.run(
                    tool + ["run", project, "--frames", "3"],
                    env=env,
                    check=True,
                    timeout=45,
                )
                sp.run(
                    [sys.executable, "-B", project / "tests/check.py"],
                    check=True,
                    env=env,
                )
            continue
        binary = build(project, load(Plan(project)))
        if kind == "native":
            with launch([binary, project / "Main.gui"], log, env) as p:
                win = show(p, "Studio Native")
                close_window(win)
                assert p.wait(timeout=7) == 0
            change(Plan(project), "select", ["page", "Settings.gui"]).apply()
            change(Plan(project), "select", ["configuration", "Debug"]).apply()
            with launch(tool + ["run", project], log, env) as p:
                wait_for_debug = time.monotonic() + 45
                while (
                    not visible("Studio Native")
                    and p.poll() is None
                    and time.monotonic() < wait_for_debug
                ):
                    time.sleep(0.1)
                win = show(p, "Studio Native")
                assert (project / "build-Debug/application").is_file()
                close_window(win)
                assert p.wait(timeout=7) == 0
            continue
        before = binary.stat().st_mtime_ns
        for file, old, new in (
            ("model.lua", "Frame %d", "Batch %d"),
            ("Main.gui", "Signal monitor", "Live samples"),
        ):
            source = project / file
            assert old in source.read_text()
            source.write_text(source.read_text().replace(old, new))
            build(project, load(Plan(project)))
            assert binary.stat().st_mtime_ns == before
        code = project / "native/samples.hpp"
        code.write_text(
            code.read_text().replace("58 + 38", "62 + 38").replace("58+38", "62+38")
        )
        build(project, load(Plan(project)))
        assert binary.stat().st_mtime_ns != before
        with launch(tool + ["run", project], log, env) as p:
            win = show(p, "Studio Scope")

            def wave():
                return pixels((25, 116, 570, 246))

            initial = wave()
            wait_for(p, lambda: wave() != initial, log)
            button = pixels((475, 30, 540, 52))
            click(win, 520, 42)
            wait_for(p, lambda: pixels((475, 30, 540, 52)) != button, log)
            time.sleep(0.6)
            still = wave()
            time.sleep(0.4)
            assert still == wave(), log.read_text()
            p.terminate()
            assert p.wait(timeout=8) == 0, log.read_text()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="studio-m4-") as directory:
        root = Path(directory)
        log = root / "session.log"
        env = dict(
            os.environ,
            XDG_STATE_HOME=directory,
            XDG_DATA_HOME=directory,
            TMPDIR=directory,
            XDG_RUNTIME_DIR=directory,
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
        )
        env.pop("WAYLAND_DISPLAY", None)
        for case in (
            preview,
            resources,
            custom,
            permission,
            hot_reload,
            books,
            center,
            generated,
        ):
            if len(sys.argv) == 1 or case.__name__ in sys.argv[1:]:
                print("X11", case.__name__, flush=True)
                case(root)
