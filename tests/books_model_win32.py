"""Exercise TextBox writeback against a fresh SQLite ledger in the real host."""

import ctypes
import os
import sqlite3
import sys
import tempfile
import time
from pathlib import Path

import win32con
import win32gui
from picker_win32 import choose_file, open_picker
from project_navigation_win32 import View, capture, launch


def until(test):
    for _ in range(100):
        if test(None):
            return
        time.sleep(0.06)
    raise AssertionError(log.read_text()[-1400:])


ctypes.windll.user32.SetProcessDPIAware()
build = Path(sys.argv[1]).resolve()
os.environ["PATH"] = str(build) + os.pathsep + os.environ["PATH"]
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
project = Path(__file__).resolve().parents[1] / "examples/books"
if (build / "simple-app-host.exe").exists():
    host = build / "simple-app-host.exe"
    project = build / "examples/books"
    os.environ["PYTHONHOME"] = str(build)
with tempfile.TemporaryDirectory(dir=build) as temp:
    os.environ.update(XDG_DATA_HOME=temp, XDG_CONFIG_HOME=temp)
    for run in range(2):
        log = build / f"books-model-{run}.log"
        with launch(
            log, [host, project, "--diagnostics", "--observe", "draft,revision,message"]
        ) as (proc, wait):
            wait('"kind":"frame"')
            time.sleep(0.35)
            main = View(proc, "Books Main")
            capture(main).save(build / f"books-main-{run}.png")
            if not run:
                main.click(478, 44)
                time.sleep(0.45)
                edit = View(proc, "Books Edit")
                edit.click(339, 122)
                edit.press(win32con.VK_END)
                for char in "234":
                    win32gui.PostMessage(edit.window, win32con.WM_CHAR, ord(char), 1)
                time.sleep(0.6)
                capture(edit).save(build / "books-draft.png")
                edit.click(315, 228)
                time.sleep(0.5)
            else:
                main.click(376, 44)
                time.sleep(0.45)
                capture(main).save(build / "books-night.png")
                main.click(493, 169)
                time.sleep(0.45)
                confirm = View(proc, "Books Confirm")
                capture(confirm).save(build / "books-confirm.png")
                confirm.close()
                time.sleep(0.45)
            db = sqlite3.connect(Path(temp) / "studio.books/books.sqlite")
            rows = db.execute("select category, amount from records").fetchall()
            db.close()
            assert ("新分类", -1234) in rows, rows
            if run:
                for x in [140, 420]:
                    choose_file(main, proc, until, x)
                csv = Path(temp) / "账本 导出.csv"
                choose_file(main, proc, until, 420, csv)
                until(
                    lambda _: (
                        csv.exists()
                        and "新分类,-1234" in csv.read_text(encoding="utf-8-sig")
                    )
                )
                choose_file(main, proc, until, 140, csv)
                with sqlite3.connect(Path(temp) / "studio.books/books.sqlite") as db:
                    until(
                        lambda _: (
                            db.execute("select count(*) from records").fetchone()[0]
                            == 6
                        )
                    )
                db.close()
            print(run, rows)
            if not run:
                dialog, _ = open_picker(main, proc, until, 140)
            main.close()
            assert proc.wait(timeout=5) == 0
            if not run:
                assert not win32gui.IsWindow(dialog)
                assert log.read_bytes().count(b'"name":"_file_selected"') == 1
