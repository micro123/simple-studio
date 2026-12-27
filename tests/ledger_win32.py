"""Develop a ledger from an empty directory using the real Windows front ends."""

import ctypes
import os
import json
import sqlite3
import sys
import tempfile
import time
import uuid
from pathlib import Path
from types import SimpleNamespace
from contextlib import closing
import win32api
import win32gui
import win32process
import win32con as key
from live_center import launch_center, wait_for, atomic
from project_navigation_win32 import View, launch, capture, ctrl
from project_selection_win32 import type_text
from picker_win32 import choose_file

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
sys.path.insert(0, str(build))
from native_gui_automation import Client

out = build / "ledger-test"
out.mkdir(exist_ok=True)


def shot(view, name):
    time.sleep(0.35)
    capture(view).save(out / (name + ".png"))


def design(project):
    page = project / "Main.gui"
    original = page.read_bytes()
    with launch(
        out / "design.log",
        [
            build / "simple-studio.exe",
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--verbose",
        ],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        time.sleep(0.4)
        v.click(274, 72)
        wait("mode=canvas")
        time.sleep(0.4)
        v.click(390, 172)
        time.sleep(0.4)
        v.press(key.VK_F6)
        wait("mode=split")
        time.sleep(0.3)
        v.click(958, 458)
        time.sleep(0.16)
        type_text(v, "FontSize")
        wait("panel=FontSize")
        shot(v, "design")
        v.click(960, 515)
        v.press(key.VK_END)
        v.press(key.VK_BACK)
        v.press(key.VK_BACK)
        type_text(v, "22")
        time.sleep(0.3)
        v.click(953, 663)
        wait("dirty=1")
        v.command("save")
        wait("已保存")
        shot(v, "saved")
        assert page.read_bytes() == original.replace(
            b"FontSize: 24", b"FontSize: 22", 1
        )
        v.close()
        assert p.wait(6) == 0


def exercise(root, language):
    project = root / "Ledger"
    project.mkdir()
    env = dict(
        os.environ,
        STUDIO_PYTHON=str(python),
        PYTHONHOME=str(python.parent),
        PYTHONUTF8="1",
        PATH=os.pathsep.join([str(python.parent), str(build), os.environ["PATH"]]),
        XDG_STATE_HOME=str(root),
        XDG_DATA_HOME=str(root),
        TEMP=str(root),
        TMP=str(root),
    )
    log = root / "center.log"
    endpoint = "ledger-" + uuid.uuid4().hex
    with (
        launch_center(root, language, build, env, project, endpoint=endpoint) as (
            p,
            _,
            trace,
            expect,
        ),
        Client.connect(
            "studio.project.center",
            endpoint,
            devtools=build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
        ) as client,
    ):
        (window_ui,) = client.windows()

        def invoke(name):
            window_ui.locator(automation_id=name).wait("enabled").invoke()

        center = View(p, "Simple Studio - Projects")

        def check(**values):
            expect(**values)
            print(language, round(time.monotonic() - start, 3), values, flush=True)
            time.sleep(0.22)

        def until(test):
            return wait_for(p, lambda: test(None), log)

        def window(title):
            handle = until(lambda _: win32gui.FindWindow(None, title))
            return View(
                SimpleNamespace(pid=win32process.GetWindowThreadProcessId(handle)[1]),
                title,
            )

        def apply(name):
            invoke(name)
            check(ready=True)
            invoke("Apply")
            check(ready=False, status="已保存")

        start = time.monotonic()
        try:
            time.sleep(0.35)
            assert not win32gui.FindWindow(None, "Books Main")
            shot(center, language + "-new")
            invoke("Kind" + language.title())
            invoke("LayoutLedger")
            apply("New")
            if language == "python":
                assert (project / "books.py").exists()
                design(project)
                apply("SplitBalance")
                assert (project / "balance.py").exists()
            else:
                assert (project / "books.lua").exists()
            center.click(760, 41)
            check(liveActive="v1", liveState="已生效")
            main = window("Books Main")
            shot(main, language + "-main")
            main.click(485, 43)
            check(report="window = edit")
            edit = window("Books Edit")
            edit.click(87, 118)
            time.sleep(0.2)
            ctrl(edit, "A")
            type_text(edit, "午餐,-28")
            check(report="draft = 午餐,-28")
            shot(edit, language + "-draft")
            file = project / ("rules.py" if language == "python" else "rules.lua")
            before = file.read_bytes()

            def save_editor(x, path, patch):
                title = "Studio Script - " + path.name
                assert not win32gui.FindWindow(None, title)
                center.click(x, 293)
                editor = window(title)
                try:
                    time.sleep(0.5)
                    patch(editor)
                    time.sleep(0.15)
                    ctrl(editor, "S")
                    shot(editor, language + "-" + path.stem)
                    editor.close()
                    until(lambda _: not win32gui.IsWindow(editor.window))
                finally:
                    if win32gui.IsWindow(editor.window):
                        pid = win32process.GetWindowThreadProcessId(editor.window)[1]
                        handle = win32api.OpenProcess(key.PROCESS_TERMINATE, False, pid)
                        win32api.TerminateProcess(handle, 1)
                        handle.Close()

            save_editor(883, file, lambda editor: type_text(editor, "!"))
            check(
                liveState="更新失败",
                liveActive="v1",
                liveJump=True,
                liveIssue=file.name + " · 第 1 行",
            )
            shot(center, language + "-reject")
            assert file.read_bytes() == b"!" + before
            save_editor(883, file, lambda editor: editor.press(key.VK_DELETE))
            check(liveState="已生效", liveActive="v3")
            assert file.read_bytes() == before
            strict = (
                file.read_text().replace("> 9", "> 2").replace("9 个字符", "2 个字符")
            )

            def limit(editor):
                # Edit both the rule and the message via the project editor.
                lines = file.read_text().splitlines()
                row = next(
                    i for i, text in enumerate(lines) if "> 9" in text or "> 2" in text
                )
                digit = "2" if "> 9" in lines[row] else "9"
                for _ in range(row):
                    editor.press(key.VK_DOWN)
                for i, suffix in enumerate(["> ", "最多 "]):
                    if i:
                        editor.press(key.VK_DOWN)
                    editor.press(key.VK_END)
                    for _ in range(
                        len(lines[row + i])
                        - lines[row + i].rindex(suffix)
                        - len(suffix)
                    ):
                        editor.press(key.VK_LEFT)
                    editor.press(key.VK_DELETE)
                    type_text(editor, digit)

            save_editor(883, file, limit)
            check(liveActive="v4")
            assert file.read_text() == strict
            assert win32gui.IsWindowVisible(edit.window)
            edit.click(310, 210)
            check(report="金额需要整数，最多 2 个字符")
            shot(edit, language + "-strict")
            save_editor(883, file, limit)
            check(liveActive="v5")
            assert file.read_bytes() == before
            edit.click(310, 210)
            check(report="已保存")
            assert not win32gui.IsWindowVisible(edit.window)
            main.click(495, 170)
            check(report="window = confirm")
            confirm = window("Books Confirm")
            shot(confirm, language + "-confirm")
            atomic(file, strict)
            check(liveState="等待确认结束", liveActive="v5")
            atomic(file, before.decode())
            check(liveSaved="v7")
            confirm.click(100, 123)
            check(liveActive="v7")
            main.click(88, 169)
            check(report="editKey = 3")
            shared = project / "Notice.gui"
            atomic(
                shared,
                shared.read_text().replace(
                    "Height: 24", 'Height: 24; Background: "#dce9fb"'
                ),
            )
            check(liveActive="v8", liveFiles="Notice.gui")
            assert win32gui.IsWindowVisible(edit.window)
            shot(edit, language + "-shared")
            edit.click(105, 210)
            check(report="dismiss    完成")
            until(lambda _: not win32gui.IsWindowVisible(edit.window))
            main.click(445, 467)
            check(report="核对 3 笔")
            assert ("3,094" if language == "python" else "3094") in trace.values[
                "report"
            ]
            shot(main, language + "-total")
            if language == "python":
                db = next(root.glob("studio.books.*/books.sqlite"))

                def records():
                    with closing(sqlite3.connect(db)) as conn:
                        return conn.execute(
                            "select category,amount from records order by id"
                        ).fetchall()

                saved = records()
                assert saved == [("工资", 3200), ("日用品", -78), ("午餐", -28)], saved
                csv = root / "账本 导出.csv"
                owner = SimpleNamespace(
                    pid=win32process.GetWindowThreadProcessId(main.window)[1]
                )
                choose_file(main, owner, until, 275, csv)
                check(report="已导出 CSV")
                assert "午餐,-28" in csv.read_text(encoding="utf-8-sig")
                choose_file(main, owner, until, 95, csv)
                check(report="已导入 3 条")
                assert records() == saved * 2
                shot(main, "csv")
                center.click(882, 139)
                check(liveRunning=False, liveState="已停止")
                center.click(882, 139)
                check(livePanel=False)
                apply("AddNative")
                assert "call_service" in (project / "balance.py").read_text()
                center.click(760, 41)
                check(liveState="已生效", liveRunning=True, nativeStatus="C++ #1")
                main = window("Books Main")
                source = project / "native/service.cpp"
                original = source.read_bytes()
                save_editor(876, source, lambda editor: type_text(editor, "@"))
                check(nativeStatus="原生源码已修改")
                center.click(760, 41)
                check(liveState="构建失败", liveJump=True)
                shot(center, "compile")

                def repair(editor):
                    editor.press(key.VK_HOME)
                    editor.press(key.VK_DELETE)
                    type_text(editor, " ")

                save_editor(883, source, repair)
                assert source.read_bytes() == b" " + original
                center.click(760, 41)
                check(liveConfirm=True, nativeStatus="C++ #3")
                center.click(735, 340)
                check(
                    liveActive="v1",
                    liveState="已生效",
                    liveConfirm=False,
                    nativeStatus="C++ #3    构建耗时",
                )
                assert not win32gui.IsWindow(main.window)
                main = window("Books Main")
                main.click(445, 467)
                check(report="核对 6 笔    结余 6,188")
                assert records() == saved * 2
                shot(main, "native")
                main.close()
                check(liveRunning=False, liveState="已退出")
                center.click(880, 139)
                check(livePanel=False)
                invoke("Open")
                time.sleep(0.45)
                center.click(875, 41)
                check(report="on_start    完成")
                main = window("Books Main")
                main.click(445, 467)
                check(report="核对 6 笔    结余 6,188")
                shot(main, "reopened")
                assert records() == saved * 2
        finally:
            shot(center, language + "-last")
            center.close()
            assert p.wait(12) == 0
            (out / (language + ".log")).write_bytes(log.read_bytes())
    assert not win32gui.IsWindow(main.window)
    assert not list(root.glob("studio-*"))
    assert not list(root.rglob("module-*"))
    if language == "python":
        db.rename(db.with_suffix(".closed"))


for language in ["python", "lua"]:
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        exercise(Path(tmp), language)
