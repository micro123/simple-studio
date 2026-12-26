"""Run S23 interactions against the deployed process, without opening the project."""

import ctypes
import itertools
import json
import os
import re
import sqlite3
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import win32api
import win32con
import win32gui
import win32process
from project_navigation_win32 import View, capture

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from diagnostics import Diagnostics

ctypes.windll.user32.SetProcessDPIAware()
run = Path(os.environ["STUDIO_DEPLOY"])
process = SimpleNamespace(pid=int(os.environ["STUDIO_PID"]))
meta = json.loads((run.parent / "app/release.json").read_bytes())
kind = meta["kind"]
out = Path(os.environ["STUDIO_ARTIFACTS"])


def wait(check, *, idle=False):
    until = time.monotonic() + 6
    while time.monotonic() < until:
        diag = Diagnostics(run)
        diag.feed((run / "startup.log").read_bytes())
        assert not diag.error, diag.error
        # A property may be published before the button accepts another command.
        if (not idle or not diag.command_busy) and check(diag.values):
            return
        time.sleep(0.08)
    raise AssertionError((diag.command, diag.values))


time.sleep(0.85)
handle = win32api.OpenProcess(0x410, False, process.pid)
try:
    modules = [
        Path(win32process.GetModuleFileNameEx(handle, m))
        for m in win32process.EnumProcessModules(handle)
    ]
finally:
    handle.Close()
app = run.parent / "app"
if kind == "python":
    assert any(
        re.fullmatch(r"python3\d\d.dll", f.name.lower()) and f.parent == app
        for f in modules
    )
    assert all(f.is_relative_to(app) for f in modules if f.suffix.lower() == ".pyd")
for f in modules:
    if (app / f.name).exists():
        assert f.is_relative_to(app), f
if kind == "native":
    main = View(process, "Studio Native")
elif meta["application"] == "studio.books":
    main = View(process, "Books Main")
    with sqlite3.connect(run.parent / "data/studio.books/books.sqlite") as db:

        def saved():
            return db.execute(
                "select count(*) from records where category='新分类' and amount=-1"
            ).fetchone()[0]

        if run.name == "run-1":
            assert not saved()
            main.click(478, 44)
            time.sleep(0.5)
            editor = View(process, "Books Edit")
            capture(editor).save(out / "edit.png")
            editor.click(315, 228)
            wait(lambda _: saved() == 1)
        else:
            assert saved() == 1

            from picker_win32 import choose_file

            before = db.execute("select * from records order by id").fetchall()
            for x in (95, 275):
                choose_file(main, process, wait, x)
                assert (
                    db.execute("select * from records order by id").fetchall() == before
                )
            csv = out / "账本 导出.csv"
            choose_file(main, process, wait, 275, csv.resolve())
            wait(
                lambda _: (
                    csv.exists() and "新分类,-1" in csv.read_text(encoding="utf-8-sig")
                )
            )
            choose_file(main, process, wait, 95, csv.resolve())
            wait(lambda _: saved() == 2)
            rows = db.execute(
                "select category,amount from records order by id"
            ).fetchall()
            assert rows == [row[1:] for row in before] * 2
            wait(lambda v: v.get("summary", "").endswith("6,242"))
elif kind == "mixed":
    main = View(process, "Studio Scope")
    wait(
        lambda v: re.fullmatch(
            r"Frame [1-9]\d* +Peak \d+ +Mean \d+\.\d", v.get("stats", "")
        )
    )
    main.click(524, 44)
    wait(lambda v: v.get("action") == "Start", idle=True)
    main.click(524, 44)
    wait(lambda v: v.get("action") == "Pause", idle=True)
elif kind in ("lua", "python"):
    main = View(process, "Studio Application")
    wait(lambda v: v.get("count") == 0)
    for n in (1, 2):
        main.click(90, 87)
        wait(lambda v, n=n: v.get("count") == n, idle=True)
else:
    raise AssertionError(kind)
time.sleep(0.2)
frame = capture(main)
frame.save(out / "main.png")
if meta["application"] == "studio.books":
    # Import, export and reconcile must remain visible after the list grows.
    for x in (95, 275, 445):
        assert frame.getpixel(
            (round(x * main.scale), frame.height - 2)
        ) == frame.getpixel((3, 3))
        assert frame.getpixel(
            (round((x - 50) * main.scale), round(467 * main.scale))
        ) == (220, 233, 251)
if kind == "mixed":
    # Each sample is a separate blue bar above the chart baseline.
    pixels = [frame.getpixel((x, round(239 * main.scale))) for x in range(frame.width)]
    bars = [color == (105, 173, 255) for color in pixels]
    assert sum(right and not left for left, right in itertools.pairwise(bars)) == 32
