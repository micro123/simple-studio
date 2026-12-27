"""Exercise the project center and its actual child hosts on a Windows desktop."""

import ctypes
import subprocess
import os
import sys
import time
import tempfile
import json
from pathlib import Path
import win32gui
import win32process
from types import SimpleNamespace
import win32con as key
from project_navigation_win32 import View, capture, launch

base = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(base / "tools"))
from diagnostics import Diagnostics
import studio_project as projects
from authoring import Plan, atomic

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
out = build / "mixed-test"
out.mkdir(exist_ok=True)
log = out / "center.log"


def until(fn, timeout=15):
    start = time.monotonic()
    while time.monotonic() - start < timeout:
        if result := fn():
            return result
        time.sleep(0.08)
    raise AssertionError(str(trace.values)[-2200:])


def window(title):
    hwnd = until(lambda: win32gui.FindWindow(None, title))
    return View(
        SimpleNamespace(pid=win32process.GetWindowThreadProcessId(hwnd)[1]), title
    )


def shot(view, name):
    time.sleep(0.35)
    capture(view).save(out / (name + ".png"))


def check(**values):
    def update():
        global offset
        with log.open("rb") as file:
            file.seek(offset)
            trace.feed(file.read())
            offset = file.tell()
        return all(
            str(v) in str(trace.values.get(k, ""))
            if k in ("liveIssue", "liveIdentity", "report", "status", "nativeStatus")
            else trace.values.get(k) == v
            for k, v in values.items()
        )

    print(round(time.monotonic() - start, 2), values, flush=True)
    until(update, 45 if "liveIdentity" in values else 15)
    time.sleep(0.18)


with tempfile.TemporaryDirectory(dir=build) as directory:
    root = Path(directory)
    project = root / "账本 Demo"
    projects.change(Plan(project), "new", ["python", "ledger"]).apply()
    model = project / "books.py"
    os.environ.update(
        STUDIO_BUILD=str(build),
        STUDIO_PYTHON=str(python),
        STUDIO_ROOT=str(project),
        STUDIO_TOOLS=str(base / "tools"),
        STUDIO_OBSERVE="message,summary,draft,window,revision",
        PYTHONHOME=str(python.parent),
        PYTHONUTF8="1",
        PATH=str(python.parent)
        + os.pathsep
        + str(build)
        + os.pathsep
        + os.environ["PATH"],
        XDG_STATE_HOME=directory,
        XDG_DATA_HOME=directory,
        TEMP=directory,
        TMP=directory,
    )
    assert not win32gui.FindWindow(None, "Books Main")
    with launch(
        out / "python.log",
        [
            host,
            project,
            "--renderer",
            "software",
            "--diagnostics",
            "--observe",
            "message",
        ],
    ) as (ordinary, wait):
        wait('"kind":"frame"')
        main = View(ordinary, "Books Main")
        main.click(445, 467)
        wait("结余 3,122")
        main.close()
        assert ordinary.wait(8) == 0
    projects.change(Plan(project), "add-native", []).apply()
    assert "call_service" in model.read_text()
    audit = root / "calls"
    atomic(
        model,
        model.read_text().replace(
            "        return await self.call_service",
            f"        with Path({str(audit)!r}).open('a') as log:\n            log.write('1')\n        return await self.call_service",
        ),
    )
    failed = subprocess.run(
        [host, project, "--frames", "2", "--renderer", "software"],
        capture_output=True,
        timeout=10,
    )
    assert failed.returncode and projects.MODULE.encode() in failed.stderr, (
        failed.stderr
    )
    observed = "liveActivity,liveState,liveSaved,liveActive,liveIssue,liveFiles,liveIdentity,liveDuration,liveJump,liveRunning,liveConfirm,report,status,building,nativeStatus,canRecover,ready"
    trace = Diagnostics(project)
    offset = 0
    start = time.monotonic()
    with launch(
        log,
        [
            host,
            base / "ui/project",
            "--renderer",
            "software",
            "--diagnostics",
            "--observe",
            observed,
        ],
    ) as (p, wait):
        wait('"kind":"frame"')
        center = View(p, "Simple Studio - Projects")
        try:
            center.click(760, 41)
            check(liveIdentity="C++ #1", liveState="已生效")
            main = window("Books Main")
            main.click(445, 467)
            check(report="结余 3,122")
            shot(center, "ready")
            shot(main, "main")
            binary = next(root.glob("studio-native-*/build-Release/*.lsplugin"))
            build_log = next(root.glob("studio-native-*/build.log"))
            stamp = (binary.stat().st_mtime_ns, build_log.read_bytes())
            rules = project / "rules.py"
            atomic(rules, rules.read_text() + "\n# update\n")
            check(liveActive="v2", liveFiles="rules.py")
            page = project / "Main.gui"
            atomic(page, page.read_text().replace("收支账本", "混合账本"))
            check(liveActive="v3", liveFiles="Main.gui")
            assert (binary.stat().st_mtime_ns, build_log.read_bytes()) == stamp
            assert len(list(root.glob("studio-native-*"))) == 1
            main.click(485, 43)
            check(report="window = edit")
            edit = window("Books Edit")
            edit.click(330, 122)
            edit.press(key.VK_END)
            win32gui.PostMessage(edit.window, key.WM_CHAR, ord("7"), 1)
            check(report="draft = 新分类, -17")
            source = project / "native/service.cpp"
            original = source.read_text()
            atomic(source, original.replace("total += amount;", "total += bad_amount;"))
            check(nativeStatus="原生源码已修改")
            center.click(760, 41)
            check(nativeStatus="构建失败", liveJump=True)
            shot(center, "error")
            center.click(880, 293)
            editor = window("Studio Script - service.cpp")
            shot(editor, "compiler")
            editor.close()
            assert win32gui.IsWindow(edit.window)
            atomic(
                source,
                "#include <thread>\n#include <chrono>\n"
                + original.replace(
                    "s64 total = 0;",
                    "std::this_thread::sleep_for(std::chrono::milliseconds(1300)); s64 total = 0;",
                ).replace("total += amount;", "total += amount + 1;"),
            )
            center.click(760, 41)
            check(liveConfirm=True, nativeStatus="C++ #3")
            shot(center, "confirm")
            center.click(870, 340)
            check(liveConfirm=False, status="已取消重启")
            assert win32gui.IsWindow(edit.window)
            center.click(760, 41)
            check(liveConfirm=True)
            center.click(580, 340)
            check(liveIdentity="C++ #3", liveState="已生效")
            assert not win32gui.IsWindow(main.window)
            backup = json.loads(
                next(root.glob("simple-studio/drafts/*.json")).read_bytes()
            )
            assert backup["draft"] == "新分类, -17"
            main = window("Books Main")
            count = len(audit.read_text())
            main.click(445, 467)
            check(liveActivity="任务    业务动作执行中        无草稿")
            original_rules = rules.read_text()
            atomic(rules, original_rules.replace("> 9", "> 2"))
            check(liveSaved="v2", liveActive="v1", liveState="等待动作结束")
            atomic(rules, original_rules)
            check(liveSaved="v3", liveActive="v3", report="结余 3,124")
            assert len(audit.read_text()) == count + 1
            app = project / "app.json"
            cfg = json.loads(app.read_bytes())
            cfg["script"]["services"] = ["ledger.missing"]
            atomic(app, json.dumps(cfg))
            check(liveState="需要重启")
            center.click(760, 41)
            check(liveConfirm=True, nativeStatus="C++ #4")
            previous_calls = len(audit.read_text())
            main.click(445, 467)
            check(report="命令执行中")
            center.click(733, 340)
            time.sleep(0.55)
            assert win32gui.IsWindow(main.window)
            check(canRecover=True, liveState="启动失败", liveIssue="ledger.missing")
            assert len(audit.read_text()) == previous_calls + 1
            shot(center, "recover")
            center.click(758 if trace.values["liveJump"] else 870, 293)
            check(
                liveIdentity="C++ #3",
                liveState="已生效",
                canRecover=False,
                nativeStatus="已恢复快照",
            )
            main = window("Books Main")
            assert "核对 2 笔" not in trace.values["report"]
            assert len(audit.read_text()) == previous_calls + 1
            main.click(445, 467)
            check(report="结余 3,124")
        finally:
            shot(center, "last")
            center.close()
            assert p.wait(12) == 0
        assert not win32gui.IsWindow(main.window)
        assert not list(root.glob("studio-*"))
        assert not list(root.rglob("module-*"))
