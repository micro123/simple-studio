"""Exercise saved project modules and transactional desktop updates on X11."""

from contextlib import contextmanager
import json
import os
from pathlib import Path
import sqlite3
import subprocess as sp
import tempfile
import sys

from PIL import ImageGrab
from live_center import launch_center, wait_for, atomic
import m4_x11 as ui
from studio_project import change, Plan, HOST, HOST_OPTIONS
from script_x11 import xdo, close_window


@contextmanager
def center(root, lang, layout):
    project = root / "project"
    change(Plan(project), "new", [lang, layout]).apply()
    if layout == "blank":
        change(Plan(project), "split-rules", []).apply()
    if layout == "ledger" and lang == "python":
        entry = project / "books.py"
        atomic(
            entry,
            entry.read_text().replace(
                "        return sum(amounts)",
                """        import asyncio
        with (Path.home() / "calls").open("a") as file:
            file.write("balance")
        await asyncio.sleep(1.6)
        return sum(amounts)""",
            ),
        )
    ui.log = root / "center.log"
    env = dict(
        os.environ,
        HOME=str(root),
        XDG_DATA_HOME=str(root),
        XDG_STATE_HOME=str(root),
        TMPDIR=str(root),
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    env.pop("WAYLAND_DISPLAY", None)
    if layout == "blank":
        # Load from the ordinary project mount before testing staged copies.
        cmd = [HOST, project, *HOST_OPTIONS, "--frames", "2"]
        sp.run(cmd, env=env, check=True, timeout=15)
        step = project / ("step.py" if lang == "python" else "step.lua")
        source = step.read_text()
        atomic(step, "invalid (")
        bad = sp.run(cmd, env=env, capture_output=True, text=True, timeout=15)
        assert bad.returncode and step.name in bad.stderr, bad.stderr
        atomic(step, source)
    with launch_center(root, lang, ui.BUILD, env, project) as (p, _, trace, check):
        win = ui.show(p, "Simple Studio - Projects")
        ui.click(win, 760, 41)
        check(liveActive="v1", liveState="已生效")
        try:
            yield p, win, project, trace, check
        finally:
            if p.poll() is None:
                close_window(win)
                assert p.wait(8) == 0
                assert not list(root.glob("studio-live-*"))


def modules(root, lang):
    with center(root, lang, "blank") as (p, win, project, trace, check):
        app = ui.show(p, "Studio Application", 1000)
        ext = ".py" if lang == "python" else ".lua"
        step = project / ("step" + ext)
        entry = project / ("model" + ext)
        original = step.read_text()

        def add(n):
            ui.click(app, 95, 105)
            check(report=f"count = {n}")

        add(1)
        atomic(step, original.replace("1", "5"))
        check(liveActive="v2", liveFiles=step.name)
        add(6)
        atomic(step, "this is broken (")
        check(liveState="更新失败", liveActive="v2", liveIssue=step.name)
        assert trace.values["liveIssue"].startswith(step.name)
        add(11)
        step.unlink()
        check(liveState="同步失败", liveIssue=step.name)
        add(16)
        atomic(entry, entry.read_text() + "\n")
        atomic(step, original.replace("1", "3"))
        check(liveState="已生效", liveActive="v4")
        add(19)
        atomic(step, original.replace("1", "7"))
        check(liveActive="v5")
        add(26)
        atomic(
            step, '__import__("os")' if lang == "python" else "return require(variable)"
        )
        check(liveState="需要重启", liveActive="v5")
        add(33)
        config = project / "app.json"
        atomic(config, config.read_text() + "\n")
        check(liveState="需要重启", liveIssue="app.json", liveActive="v5")


def desktop(root, lang):
    with center(root, lang, "ledger") as (p, win, project, trace, check):
        main = ui.show(p, "Books Main", 0)
        ext = ".py" if lang == "python" else ".lua"
        rules = project / ("rules" + ext)
        original = rules.read_text()
        home = project / "Main.gui"
        edit = project / "Edit.gui"
        shared = project / "Notice.gui"
        app = json.loads((project / "app.json").read_text())
        db = root / app["applicationId"] / "books.sqlite"

        def rows():
            if lang == "lua":
                return []
            with sqlite3.connect(db) as conn:
                return conn.execute("select * from records order by id").fetchall()

        before = rows()
        if lang == "python":
            with sqlite3.connect(db) as conn:
                conn.executescript("""
                    create table writes(op, id);
                    create trigger added after insert on records begin insert into writes values('insert',new.id); end;
                    create trigger changed after update on records begin insert into writes values('update',new.id); end;
                    create trigger removed after delete on records begin insert into writes values('delete',old.id); end;
                """)
        ui.click(main, 375, 43)
        check(report="theme    完成")

        def color(x, y):
            return (
                ImageGrab.grab((x, y, x + 1, y + 1), xdisplay=os.environ["DISPLAY"])
                .convert("RGB")
                .getpixel((0, 0))
            )

        wait_for(p, lambda: color(16, 16) == (21, 35, 54), ui.log)

        def editor(x=485, y=43):
            xdo("windowraise", main)
            ui.click(main, x, y)
            return ui.show(p, "Books Edit", 620)

        def type_text(text):
            ui.click(dialog, 85, 118)
            xdo("key", "ctrl+a")
            xdo("type", "--delay", 35, text)
            check(report="draft = " + text)

        def copied():
            xdo("key", "ctrl+a", "ctrl+c")
            return sp.check_output(
                ["xclip", "-selection", "clipboard", "-o"], timeout=3
            ).decode()

        def header():
            return ui.pixels((20, 20, 170, 76))

        def same():
            assert (
                ui.visible("Books Main") == main and ui.visible("Books Edit") == dialog
            )
            assert not ui.visible("Books Confirm")

        dialog = editor()
        type_text("Lunch,-28")
        first = header()
        content = edit.read_text()
        atomic(edit, content.replace("分类与金额", "输入分类与金额"))
        check(liveActive="v2")
        same()
        assert copied() == "Lunch,-28"
        atomic(edit, content.replace("script.paper", "script.missing"))
        check(liveState="更新失败", liveActive="v2")
        atomic(home, home.read_text().replace("收支账本", "本月账本"))
        check(liveSaved="v4", liveState="更新失败", liveActive="v2")
        assert header() == first
        atomic(edit, content)
        check(liveActive="v5")
        wait_for(p, lambda: header() != first, ui.log)
        same()
        atomic(
            shared,
            shared.read_text().replace(
                "Height: 24", 'Height: 24; Background: "#31445a"'
            ),
        )
        check(liveActive="v6")
        wait_for(p, lambda: color(50, 420) == color(660, 165) == (49, 68, 90), ui.log)
        assert color(16, 16) == (21, 35, 54)
        assert copied() == "Lunch,-28"
        atomic(rules, "broken (")
        check(liveState="更新失败", liveActive="v6", liveIssue=rules.name)
        same()
        failed = (
            original.replace("return totals(records)", 'raise ValueError("restore")')
            if lang == "python"
            else original.replace(
                "return rules.totals(state.records)", 'error("restore")'
            )
        )
        atomic(rules, failed)
        check(liveSaved="v8", liveState="更新失败", liveActive="v6")
        assert rows() == before
        strict = original.replace("> 9", "> 2")
        atomic(rules, strict)
        check(liveActive="v9")
        same()
        ui.click(dialog, 310, 210)
        check(report="金额需要整数")
        assert rows() == before
        atomic(rules, original)
        check(liveActive="v10")
        ui.click(dialog, 310, 210)
        wait_for(p, lambda: not ui.visible("Books Edit"), ui.log)
        check(report="已保存")
        saved = rows()
        if lang == "python":
            assert saved == before + [(3, "Lunch", -28)], saved
        dialog = editor(88, 169)
        check(report="editKey = 3")
        type_text("Dinner,-42")
        atomic(rules, original + "\n")
        check(liveActive="v11")
        assert rows() == saved
        ui.click(dialog, 110, 210)
        wait_for(p, lambda: not ui.visible("Books Edit"), ui.log)
        assert rows() == saved
        confirm_page = project / "Confirm.gui"
        atomic(confirm_page, confirm_page.read_text().replace("#ae3441", "#a32751"))
        check(liveActive="v12")
        assert not ui.visible("Books Confirm")
        ui.click(main, 495, 170)
        confirm = ui.show(p, "Books Confirm", 620)
        assert color(880, 123) == (163, 39, 81)
        atomic(rules, strict)
        check(liveState="等待确认结束", liveActive="v12")
        atomic(rules, original)
        check(liveSaved="v14", liveState="等待确认结束")
        ui.click(confirm, 100, 123)
        check(liveActive="v14")
        assert rows() == saved
        dialog = editor(88, 169)
        type_text("Dinner,-42")
        entry = project / ("books" + ext)
        atomic(entry, entry.read_text() + "\n")
        check(liveState="需要重启")
        xdo("windowraise", win)
        ui.click(win, 760, 41)
        check(liveConfirm=True)
        ui.click(win, 870, 340)
        check(liveConfirm=False)
        same()
        assert rows() == saved
        xdo("windowraise", dialog)
        ui.click(dialog, 310, 210)
        wait_for(p, lambda: not ui.visible("Books Edit"), ui.log)
        if lang == "python":
            assert rows() == before + [(3, "Dinner", -42)]
        dialog = editor(88, 169)
        type_text("Backup,-15")
        xdo("windowraise", win)
        ui.click(win, 760, 41)
        check(liveConfirm=True)
        ui.click(win, 580, 340)
        check(liveConfirm=False, liveActive="v1", liveState="已生效")
        backup = json.loads(
            next((root / "simple-studio/drafts").glob("*.json")).read_text()
        )
        assert backup["draft"] == "Backup,-15" and backup["key"] == "3", backup
        if lang == "python":
            assert rows() == before + [(3, "Dinner", -42)]
            with sqlite3.connect(db) as conn:
                assert conn.execute("select * from writes").fetchall() == [
                    ("insert", 3),
                    ("update", 3),
                ]
                assert conn.execute(
                    "select value from preferences where key='theme'"
                ).fetchone() == ("dark",)
        old = trace.values["liveIdentity"]
        xdo("windowraise", win)
        ui.click(win, 760, 41)
        check(liveConfirm=True)
        ui.click(win, 745, 340)
        check(liveConfirm=False, liveState="已生效")

        def changed():
            check(liveConfirm=False)
            return old != trace.values["liveIdentity"]

        wait_for(p, changed, ui.log)
        check(liveState="已生效")
        assert len(list((root / "simple-studio/drafts").glob("*.json"))) == 1
        if lang == "python":
            main = ui.show(p, "Books Main", 0)
            ui.click(main, 445, 467)
            check(report="命令执行中")
            atomic(rules, strict)
            check(liveState="等待动作结束", liveActive="v1")
            atomic(rules, original)
            check(liveActive="v3", report="核对 3 笔")
            assert (root / "calls").read_text() == "balance"


if __name__ == "__main__":
    for test in (modules, desktop):
        for lang in ("python", "lua"):
            if len(sys.argv) > 1 and test.__name__ + lang not in sys.argv[1:]:
                continue
            print(test.__name__, lang, flush=True)
            with tempfile.TemporaryDirectory(prefix="studio-project-live-") as tmp:
                test(Path(tmp), lang)
