"""Start real trusted sessions through the project center on development desktops."""

import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys
import tempfile
import time
from contextlib import contextmanager

from layout_baseline import launch, wait_for

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from studio_project import ROOT, settings
from authoring import atomic
from diagnostics import Diagnostics


def counter(root, lang):
    project = shutil.copytree(ROOT / "examples/counter", root / ("计数 " + lang))
    name = "counter.py" if lang == "python" else "counter.lua"
    app = json.loads((project / "app.json").read_text())
    app["script"]["entry"] = name
    (project / "app.json").write_text(json.dumps(app))
    (project / "studio.json").write_text(json.dumps(settings(lang, ["Main.gui"])))
    return project


@contextmanager
def launch_center(root, lang, build, base_env, project=None, *, endpoint=None):
    project = project or counter(root, lang)
    log = root / "center.log"
    env = dict(
        base_env,
        STUDIO_ROOT=str(project),
        STUDIO_TOOLS=str(ROOT / "tools"),
        STUDIO_BUILD=str(build),
        STUDIO_PYTHON=base_env.get("STUDIO_PYTHON", sys.executable),
        STUDIO_OBSERVE="count,summary,window,draft,message,revision,editKey,action,stats",
        STUDIO_LIGHT="1" if lang == "lua" else "0",
    )
    env.pop("STUDIO_ARTIFACTS", None)
    observed = "liveState,liveSaved,liveActive,liveIssue,liveFiles,liveIdentity,liveDuration,liveJump,liveRunning,liveConfirm,report,status,ready,livePanel,nativeStatus,canRecover,serviceResult,liveActivity"
    with launch(
        [
            build / "_deps/libsimple/tools/simple-app-host/simple-app-host",
            ROOT / "ui/project",
            "--renderer",
            "software",
            "--diagnostics",
            "--observe",
            observed,
            *(["--automation", endpoint] if endpoint else []),
        ],
        log,
        env,
    ) as p:
        wait_for(p, lambda: '"kind":"frame"' in log.read_text(), log)
        trace = Diagnostics(project)
        offset = 0

        def check(**values):
            def ok():
                nonlocal offset
                with log.open("rb") as stream:
                    stream.seek(offset)
                    trace.feed(stream.read())
                    offset = stream.tell()
                return all(
                    (
                        str(v) in str(trace.values.get(k))
                        if k
                        in (
                            "report",
                            "liveIssue",
                            "nativeStatus",
                            "status",
                            "serviceResult",
                            "liveActivity",
                        )
                        else trace.values.get(k) == v
                    )
                    for k, v in values.items()
                )

            try:
                wait_for(
                    p,
                    ok,
                    log,
                    timeout=45
                    if "nativeStatus" in values
                    or values.get("liveState") == "构建失败"
                    or values.get("report") == "on_start    完成"
                    else 8,
                )
            except RuntimeError:
                print("Expected", values, "got", trace.values, flush=True)
                raise

        yield p, project, trace, check


def exercise_x11(root, lang):
    import m4_x11 as ui
    from script_x11 import close_window, xdo

    ui.log = root / "center.log"
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(root),
        XDG_RUNTIME_DIR=str(root),
        TMPDIR=str(root),
        XMODIFIERS="@im=none",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
    )
    env.pop("WAYLAND_DISPLAY", None)
    with launch_center(root, lang, ui.BUILD, env) as (p, project, trace, check):
        entry = project / ("counter.py" if lang == "python" else "counter.lua")
        original = entry.read_text()
        page = project / "Main.gui"
        gui = page.read_text()
        center = ui.show(p, "Simple Studio - Projects")
        assert not ui.visible("Studio Counter")

        def click(x, y):
            xdo("windowraise", center)
            ui.click(center, x, y)

        def increment(n):
            ui.click(win, 100, 143)
            check(report=f"count = {n}")
            assert re.search(rf"count = {n}\b", trace.values["report"])

        def applied(n):
            check(liveSaved=f"v{n}", liveActive=f"v{n}", liveState="已生效")
            assert re.fullmatch(r"\d+\.\d ms", trace.values["liveDuration"])

        click(760, 41)
        win = ui.show(p, "Studio Counter", 1030)
        applied(1)
        assert "PID" in trace.values["liveIdentity"]
        assert not (project / ".studio-live").exists()
        increment(1)
        atomic(entry, original + "\nthis is broken (\n")
        check(
            liveState="更新失败",
            liveActive="v1",
            liveSaved="v2",
            liveIssue=entry.name,
            liveJump=True,
        )
        print(lang, "rejected", trace.values["liveIssue"], flush=True)
        assert "第 " in trace.values["liveIssue"]
        assert ".studio-updates" not in trace.values["liveIssue"]
        click(875, 290)
        ui.show(p, "Studio Script - " + entry.name)
        # The insertion point must be at the reported line in the original project.
        xdo("key", "shift+End", "ctrl+c")
        copied = sp.check_output(["xclip", "-selection", "clipboard", "-o"], timeout=4)
        assert copied.strip() == b"this is broken (", copied
        xdo("key", "ctrl+shift+q")
        wait_for(p, lambda: not ui.visible("Studio Script - " + entry.name), ui.log)
        increment(2)
        fixed = original.replace("+ 1", "+ 5").replace("+= 1", "+= 5")
        atomic(entry, fixed)
        applied(3)
        increment(7)
        grant = next(root.glob("studio-live-*/.studio-live"))
        grant.unlink()
        check(liveState="已撤销")
        assert not grant.parent.exists()
        atomic(entry, original)
        time.sleep(0.6)
        increment(12)
        assert ui.visible("Studio Counter") == win
        identity = trace.values["liveIdentity"]
        click(760, 41)

        check(liveRunning=True, liveState="已生效", liveActive="v1")
        win = ui.show(p, "Studio Counter", 1030)
        applied(1)
        assert identity != trace.values["liveIdentity"]
        increment(1)
        atomic(page, "component Main {")
        check(
            liveState="更新失败", liveSaved="v2", liveActive="v1", liveIssue="Main.gui"
        )
        assert trace.values["liveIssue"].startswith("Main.gui"), trace.values[
            "liveIssue"
        ]
        increment(2)
        atomic(page, gui.replace('Increment"', 'Count"'))
        applied(3)
        increment(3)
        for delta in (2, 3, 6):
            atomic(
                entry,
                original.replace("+ 1", f"+ {delta}").replace("+= 1", f"+= {delta}"),
            )
        check(liveState="已生效", liveFiles=entry.name)
        increment(9)
        if lang == "python":
            slow = original.replace(
                "def increment(self):",
                "async def increment(self):\n        import asyncio\n        await asyncio.sleep(1.4)",
            )
            atomic(entry, slow)
            prior = int(trace.values["liveSaved"][1:])
            applied(prior + 1)
            ui.click(win, 100, 143)
            check(report="命令执行中")
            atomic(entry, fixed)
            check(
                liveState="等待动作结束",
                liveSaved=f"v{prior + 2}",
                liveActive=f"v{prior + 1}",
            )
            atomic(entry, original)
            applied(prior + 3)
            increment(11)
        click(880, 140)
        check(liveState="已停止", liveRunning=False)
        assert not ui.visible("Studio Counter") and not list(root.glob("studio-live-*"))
        atomic(entry, "syntax error (")
        click(760, 41)
        check(
            liveState="启动失败",
            liveRunning=False,
            liveActive="—",
            liveIssue=entry.name,
        )
        assert not list(root.glob("studio-live-*"))
        atomic(entry, original)
        click(760, 41)
        win = ui.show(p, "Studio Counter", 1030)
        applied(1)
        close_window(win)
        check(liveState="已退出", liveRunning=False)
        assert not list(root.glob("studio-live-*"))
        click(760, 41)
        win = ui.show(p, "Studio Counter", 1030)
        applied(1)
        if lang == "python":
            close_window(center)
            assert p.wait(8) == 0
            assert not ui.visible("Studio Counter") and not list(
                root.glob("studio-live-*")
            )
            return
        other = root / "other"
        other.mkdir()
        click(174, 91)
        xdo("key", "ctrl+a")
        sp.run(
            ["xclip", "-selection", "clipboard", "-loops", "1"],
            input=str(other).encode(),
            stderr=sp.DEVNULL,
            check=True,
        )
        xdo("key", "ctrl+v")
        click(672, 90)
        wait_for(p, lambda: not ui.visible("Studio Counter"), ui.log)
        wait_for(p, lambda: not list(root.glob("studio-live-*")), ui.log)
        close_window(center)
        assert p.wait(8) == 0


def exercise_wayland(d, build):
    with launch_center(d.root, "python", build, d.env) as (p, project, trace, check):
        log = d.root / "center.log"
        entry = project / "counter.py"
        source = entry.read_text()
        d.focus(p)
        d.click(760, 41)
        check(liveState="已生效", liveActive="v1")

        def app():
            return next(
                (
                    w
                    for w in d.windows()
                    if w["app_id"] == "studio.counter" and w["shell"] == "xdg_shell"
                ),
                None,
            )

        window = wait_for(p, app, log)
        d.rect = window["rect"]
        d.click(100, 143)
        check(report="count = 1")
        atomic(entry, source + "\nbad (\n")
        check(liveState="更新失败", liveActive="v1")
        d.click(100, 143)
        check(report="count = 2")
        atomic(entry, source.replace("+= 1", "+= 5"))
        check(liveState="已生效", liveActive="v3")
        d.click(100, 143)
        check(report="count = 7")
        assert app()["id"] == window["id"]
        d.msg('[app_id="studio.project.center"] focus')
        d.focus(p)
        d.click(878, 140)
        check(liveState="已停止")
        assert not app() and not list(d.root.glob("studio-live-*"))
        d.msg('[app_id="studio.project.center"] kill')
        assert p.wait(timeout=8) == 0
        print("PASS Wayland center, error recovery, stop")


if __name__ == "__main__":
    for lang in ("python", "lua"):
        with tempfile.TemporaryDirectory(prefix="studio-m35-") as folder:
            exercise_x11(Path(folder), lang)
            print("PASS", lang, flush=True)
