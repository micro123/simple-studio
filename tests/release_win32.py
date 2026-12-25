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


def wait(check):
    until = time.monotonic() + 6
    while time.monotonic() < until:
        diag = Diagnostics(run)
        diag.feed((run / "startup.log").read_bytes())
        assert not diag.error, diag.error
        if check(diag.values):
            return
        time.sleep(0.08)
    raise AssertionError(diag.values)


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
elif kind == "mixed":
    main = View(process, "Studio Scope")
    wait(
        lambda v: re.fullmatch(
            r"Frame [1-9]\d* +Peak \d+ +Mean \d+\.\d", v.get("stats", "")
        )
    )
    main.click(524, 44)
    wait(lambda v: v.get("action") == "Start")
    # Allow the button to leave its busy state before a separate resume click.
    time.sleep(0.25)
    main.click(524, 44)
    wait(lambda v: v.get("action") == "Pause")
elif kind in ("lua", "python"):
    main = View(process, "Studio Application")
    for n in (1, 2):
        main.click(90, 137)
        wait(lambda v, n=n: v.get("count") == n)
else:
    raise AssertionError(kind)
time.sleep(0.2)
frame = capture(main)
frame.save(out / "main.png")
if kind == "mixed":
    # Each sample is a separate blue bar above the chart baseline.
    pixels = [frame.getpixel((x, round(239 * main.scale))) for x in range(frame.width)]
    bars = [color == (105, 173, 255) for color in pixels]
    assert sum(right and not left for left, right in itertools.pairwise(bars)) == 32
