"""Isolated model and X11 cases for the Studio CI example."""

import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess as sp
import sys
import time

import m4_projects
import m4_x11 as ui
import script_x11 as script
from authoring import BUILD, ROOT
from diagnostics import Diagnostics
from layout_baseline import launch, wait_for
from studio_project import HOST

root = Path(os.environ["XDG_DATA_HOME"])
out = Path(os.environ["STUDIO_ARTIFACTS"])
log = ui.log = root / "host.log"
ui.env = script.env = os.environ.copy()
script.host = HOST


def counter(name):
    backend = {"counter.lua": "lua", "counter.py": "python"}[name]
    sp.run(
        [BUILD / "studio-script-models", HOST.parent, backend],
        cwd=ROOT / "examples/counter",
        check=True,
    )


def screenshot(window, name):
    sp.run(["import", "-window", window, out / name], check=True, timeout=5)


def save_error(center):
    project = root / "project"
    ui.change(ui.Plan(project), "new", ["python", "ledger"]).apply()
    source = project / "books.py"
    text = source.read_text().replace(
        "            values = self.validate",
        """            if category == "Crash":
                self._host.log.info("checking save")
                raise RuntimeError("Save test failure")
            values = self.validate""",
    )
    source.write_text(text)
    lineno = text[: text.index('raise RuntimeError("Save test')].count("\n") + 1
    db = (
        root
        / json.loads((project / "app.json").read_text())["applicationId"]
        / "books.sqlite"
    )

    def rows():
        with sqlite3.connect(db) as conn:
            return conn.execute(
                "select category, amount from records order by id"
            ).fetchall()

    args = [
        HOST,
        project,
        "--renderer",
        "software",
        "--backend",
        "x11",
        "--diagnostics",
        "--observe",
        "revision,window,message",
    ]
    if center:
        args = [
            sys.executable,
            "-B",
            ROOT / "tools/studio_project.py",
            "center",
            project,
            "--observe",
            "revision,window",
        ]
    with launch(args, log, ui.env) as p:
        try:
            if center:
                main = ui.show(p, "Simple Studio - Projects")
                ui.click(main, 880, 42)
            books = ui.show(p, "Books Main")
            ui.click(books, 485, 43)
            edit = ui.show(p, "Books Edit", 620)

            def save(data):
                ui.xdo("windowraise", edit)
                ui.click(edit, 78, 118)
                ui.xdo("key", "--delay", 85, "ctrl+a")
                ui.xdo("type", "--delay", 40, data)
                ui.click(edit, 310, 210)
                time.sleep(0.35)

            save("Food,bad")
            assert len(rows()) == 2 and ui.visible("Books Edit")
            if not center:
                wait_for(p, lambda: "金额需要整数" in log.read_text(), log)
            save("Crash,123")
            assert len(rows()) == 2 and ui.visible("Books Edit")
            if center:
                time.sleep(0.6)
                ui.xdo("windowraise", main)
                screenshot(main, "exception.png")
                for x, name, needle in [
                    (329, "Edit.gui", "script.save()"),
                    (437, "books.py", "raise RuntimeError"),
                ]:
                    ui.xdo("windowraise", main)
                    ui.click(main, x, 42)
                    editor = ui.show(p, "Studio Script - " + name)
                    ui.xdo("key", "Home", "shift+End", "ctrl+c")
                    time.sleep(0.15)
                    line = sp.check_output(
                        ["xclip", "-selection", "clipboard", "-o"], text=True, timeout=3
                    )
                    assert needle in line, (needle, line)
                    ui.xdo("key", "ctrl+shift+q")
                    wait_for(p, lambda: not ui.visible("Studio Script - " + name), log)
            else:
                data = log.read_bytes()
                trace = Diagnostics(project)
                trace.feed(data)
                assert trace.positions.keys() == {"binding", "exception"}, data
                assert trace.positions["binding"][0] == "Edit.gui"
                assert text[: trace.positions["exception"][1]].count("\n") + 1 == lineno
                assert trace.values.keys() == {"revision", "window", "message"}, data
                assert "checking save" in trace.render(None), data
                assert b'"name":"draft"' not in data
            save("Food,-123")
            wait_for(p, lambda: not ui.visible("Books Edit"), log)
            assert len(rows()) == 3 and rows()[-1] == ("Food", -123)
            script.close_window(books)
            if center:
                wait_for(p, lambda: not ui.visible("Books Main"), log)
                script.close_window(main)
            assert p.wait(timeout=8) == 0
        except Exception:
            print(log.read_text()[-4500:])
            raise


def lua_error():
    project = shutil.copytree(ROOT / "examples/counter", root / "lua")
    source = project / "counter.lua"
    source.write_text(
        source.read_text().replace("self.count = self.count + 1", 'error("example")')
    )
    with launch(
        [HOST, project, "--backend", "x11", "--renderer", "software", "--diagnostics"],
        log,
        ui.env,
    ) as p:
        main = ui.show(p, "Studio Counter")
        ui.click(main, 92, 135)
        wait_for(p, lambda: '"kind":"script"' in log.read_text(), log)
        trace = Diagnostics(project)
        trace.feed(log.read_bytes())
        assert "stack traceback" in trace.error and trace.positions.keys() == {
            "binding",
            "exception",
        }, log.read_text()
        assert not trace.values
        script.close_window(main)
        assert p.wait(timeout=7) == 0


if __name__ == "__main__":
    case, *params = sys.argv[1:]
    if case == "lua_error":
        lua_error()
    elif case == "model":
        if params[0] == "books":
            m4_projects.books(root)
        else:
            counter(*params)
    elif case == "counter":
        script.run_counter(root, *params)
    elif case == "books":
        ui.books(root)
    elif case in ("exception", "jump"):
        save_error(case == "jump")
    else:
        raise ValueError(case)
