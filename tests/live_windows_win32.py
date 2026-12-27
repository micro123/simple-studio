"""Verify grouped snapshots on a Windows desktop with real child windows."""

import ctypes
import os
import re
import sqlite3
import sys
import tempfile
import time
from contextlib import closing
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
import win32process

from live_center import atomic, launch_center, wait_for
from project_navigation_win32 import View, capture, ctrl
from project_selection_win32 import type_text
from authoring import Plan
import studio_project as projects

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
out = build / "m48"
out.mkdir(exist_ok=True)


def exercise(directory, lang):
    root = Path(directory)
    scope = lang == "scope"
    project = root / ("分析仪" if scope else "账本")
    projects.change(
        Plan(project), "new", ["mixed", "dashboard"] if scope else [lang, "ledger"]
    ).apply()
    if lang == "python":
        projects.change(Plan(project), "split-balance", []).apply()
        projects.change(Plan(project), "add-native", []).apply()
    env = dict(
        os.environ,
        STUDIO_PYTHON=str(python),
        PYTHONHOME=str(python.parent),
        PYTHONUTF8="1",
        PATH=os.pathsep.join([str(python.parent), str(build), os.environ["PATH"]]),
        XDG_STATE_HOME=directory,
        XDG_DATA_HOME=directory,
        TEMP=directory,
        TMP=directory,
    )
    with launch_center(root, "lua" if scope else lang, build, env, project) as (
        p,
        _,
        trace,
        expect,
    ):
        center = View(p, "Simple Studio - Projects")

        def check(**values):
            print(lang, values, flush=True)
            expect(**values)
            time.sleep(0.2)

        def window(title):
            handle = wait_for(
                p, lambda: win32gui.FindWindow(None, title), root / "center.log"
            )
            return View(
                SimpleNamespace(pid=win32process.GetWindowThreadProcessId(handle)[1]),
                title,
            )

        def shot(view, name):
            time.sleep(0.25)
            capture(view).save(out / f"{lang}-{name}.png")

        try:
            time.sleep(0.3)
            center.click(760, 41)
            check(liveRunning=True)
            check(liveActive="v1", liveState="已生效")
            if lang != "lua":
                center.click(66, 370)
                check(serviceResult="sample(int64) → int64[]")
                shot(center, "methods")
                center.click(810, 370)
                check(
                    serviceResult="self:call(service"
                    if scope
                    else "await self.call_service"
                )
                shot(center, "call")
                center.click(360, 370)
                ctrl(center, "A")
                type_text(center, "counter.math balance [1,true]")
                center.press(key.VK_RETURN)
                check(serviceResult="参数[1] 需要 int64")
                shot(center, "type")
                ctrl(center, "A")
                type_text(
                    center,
                    "counter.math balance ["
                    + ",".join(str(i) for i in range(280))
                    + "]",
                )
                center.press(key.VK_RETURN)
                # Property observations are capped at 512 bytes. Inspect the full
                # output in the real text area after scrolling.
                check(serviceResult="98, 99")
                center.click(370, 490)
                center.press(key.VK_END)
                center.press(key.VK_NEXT)
                shot(center, "long")
                center.click(898, 370)
                check(serviceResult="")
                assert not trace.values["serviceResult"]

            if scope:
                main = window("Studio Scope")
                check(report="Limit 110")
                main.click(524, 44)
                check(report="action = Start", liveActivity="已暂停")
                frame = re.search(r"Frame (\d+)", trace.values["report"])[1]

                def waveform():
                    return (
                        capture(main)
                        .crop(tuple(round(x * main.scale) for x in (90, 140, 430, 211)))
                        .tobytes()
                    )

                shot(main, "paused")
                before = waveform()
                rules = project / "analysis.lua"
                original = rules.read_text()
                atomic(rules, original.replace("limit = 110", "limit = 90"))
                check(liveActive="v2", report=f"Frame {frame}    Limit 90")
                atomic(
                    rules,
                    original.replace(
                        "return string.format", "return false and string.format"
                    ),
                )
                check(
                    liveActive="v2",
                    liveState="更新失败",
                    liveIssue="Invalid signal analysis",
                )
                shot(center, "rejected")
                atomic(rules, original.replace("limit = 110", "limit = 85"))
                check(liveActive="v4", report=f"Frame {frame}    Limit 85")
                assert "High" in trace.values["report"]
                page = project / "Main.gui"
                page_text = page.read_text()
                atomic(
                    page,
                    page_text.replace("CartesianChart Chart", "CartesianChart Missing"),
                )
                check(
                    liveActive="v4",
                    liveState="更新失败",
                    liveIssue="Missing CartesianChart",
                )
                atomic(page, page_text.replace("Signal monitor", "Alarm monitor"))
                check(liveActive="v6")
                shot(main, "alarm")
                assert waveform() == before
                main.click(524, 44)
                check(report="action = Pause", liveActivity="采集中")
                for i in range(4, 9):
                    atomic(rules, original.replace("limit = 110", f"limit = {100 + i}"))
                    time.sleep(0.075)
                check(liveState="已生效", report="Limit 108")
                assert int(re.search(r"Frame (\d+)", trace.values["report"])[1]) > int(
                    frame
                )
                assert main.window == window("Studio Scope").window
                shot(main, "running")
                assert waveform() != before
                entry = project / "model.lua"
                atomic(entry, entry.read_text() + "\n")
                check(liveState="需要重启")
                center.click(760, 41)
                check(liveConfirm=True)
                shot(center, "restart")
                center.click(870, 340)
                check(liveConfirm=False, status="已取消重启")
                assert main.window == window("Studio Scope").window
                center.click(760, 41)
                check(liveConfirm=True)
                center.click(726, 340)
                check(
                    liveConfirm=False,
                    liveActive="v1",
                    liveState="已生效",
                    report="Limit 108",
                )
                assert main.window != window("Studio Scope").window
                return

            main = window("Books Main")
            if lang == "python":
                db = next(root.rglob("books.sqlite"))
                with closing(sqlite3.connect(db)) as conn:
                    conn.executescript("""
                    create table writes(op, id);
                    create trigger added after insert on records begin insert into writes values('insert',new.id); end;
                    create trigger changed after update on records begin insert into writes values('update',new.id); end;
                    create trigger removed after delete on records begin insert into writes values('delete',old.id); end;
                    """)
            main.click(485, 43)
            check(report="window = edit")
            edit = window("Books Edit")
            edit.click(150, 120)
            ctrl(edit, "A")
            type_text(edit, "Lunch,-28")
            check(report="draft = Lunch,-28", liveActivity="草稿 9 字节")
            shared = project / "Notice.gui"
            original = shared.read_text()
            atomic(shared, original.replace("script.message", "script.missing"))
            check(liveState="更新失败", liveActive="v1")
            atomic(
                shared, original.replace("取消", "返回").replace("#dce9fb", "#a2e8c0")
            )
            check(liveActive="v3")
            shot(edit, "shared")
            type_text(edit, "7")
            check(report="draft = Lunch,-287")
            edit.press(key.VK_BACK)
            check(report="draft = Lunch,-28 ", liveActivity="草稿 9 字节")
            rules = project / ("rules.py" if lang == "python" else "rules.lua")
            original = rules.read_text()
            atomic(rules, original.replace("> 9", "> 2"))
            check(liveActive="v4")
            edit.click(310, 210)
            check(report="金额需要整数")
            atomic(rules, original)
            check(liveActive="v5")
            assert edit.window == window("Books Edit").window
            edit.click(310, 210)
            check(report="已保存")
            main.click(495, 170)
            check(report="window = confirm", liveActivity="等待对话框关闭")
            assert "无草稿" in trace.values["liveActivity"]
            modal = window("Books Confirm")
            shot(modal, "modal")
            atomic(rules, original.replace("> 9", "> 2"))
            check(liveState="等待确认结束", liveSaved="v6")
            main.click(485, 43)
            atomic(rules, original)
            check(liveSaved="v7", liveActive="v5", liveState="等待确认结束")
            assert not win32gui.IsWindowVisible(edit.window)
            shot(center, "waiting")
            modal.click(95, 123)
            check(liveActive="v7", liveActivity="空闲")
            main.click(88, 169)
            check(report="editKey = 3")
            edit.click(150, 120)
            ctrl(edit, "A")
            type_text(edit, "Dinner,-42")
            check(report="draft = Dinner,-42")
            if lang == "python":
                module = project / "balance.py"
                balance = module.read_text()
                atomic(module, "def balance(model, amounts): return 0")
                check(liveActive="v7", liveState="更新失败", liveIssue="balance.py")
                atomic(module, balance.replace("return await", "return 10 + await"))
            else:
                atomic(rules, original + "\n")
            check(liveActive="v9" if lang == "python" else "v8")
            shot(center, "draft")
            edit.click(310, 210)
            check(report="已保存")
            main.click(445, 467)
            check(report="3,090" if lang == "python" else "3080")
            if lang == "python":
                # Undo the temporary +10 calculation, then reopen the same database.
                atomic(module, balance)
                check(liveActive="v10")
                center.click(760, 41)
                check(liveConfirm=True)
                center.click(726, 340)
                check(
                    liveConfirm=False,
                    liveActive="v1",
                    liveState="已生效",
                )
                previous = main.window
                main = window("Books Main")
                assert main.window != previous
                main.click(445, 467)
                check(report="核对 3 笔    结余 3,080")
                with closing(sqlite3.connect(db)) as conn:
                    assert conn.execute("select * from writes").fetchall() == [
                        ("insert", 3),
                        ("update", 3),
                    ]
                    assert conn.execute(
                        "select * from records where id=3"
                    ).fetchone() == (3, "Dinner", -42)
            shot(main, "total")
        finally:
            shot(center, "last")
            center.close()
            assert p.wait(12) == 0
            assert not list(root.glob("studio-*"))


for lang in sys.argv[3:] or ("scope", "python", "lua"):
    with tempfile.TemporaryDirectory(dir=build) as directory:
        exercise(directory, lang)
