"""Exercise a disposable Studio copy of the real signal analysis page."""

import ctypes
import csv
import json
import os
import shutil
import sys
import time
from pathlib import Path

import win32con as key
import win32gui
from PIL import ImageChops
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio, lab, out = map(lambda s: Path(s).resolve(), sys.argv[1:])
started = time.monotonic()
out.mkdir(parents=True)
app = out / "analysis"
app.mkdir()
page = app / "native-gui/AnalysisWorkbench.gui"
page.parent.mkdir()
shutil.copy2(lab.parent / "native-gui" / page.name, page)
shutil.copy2(lab, app / lab.name)
os.chdir(out)
os.environ["PATH"] = str(lab.parent) + os.pathsep + os.environ["PATH"]
with launch(
    out / "edit.log",
    [studio, "--project", page.parent, "--entry", page.name, "--verbose"],
) as (p, wait):
    wait("file=AnalysisWorkbench.gui")
    v = View(p, "Simple Studio - Project")
    time.sleep(0.4)
    v.click(405, 138)
    v.press(key.VK_HOME)
    for _ in range(15):
        v.press(key.VK_DOWN)
    v.press(key.VK_HOME)
    for _ in range(len('            Button Run { Text: tr("')):
        v.press(key.VK_RIGHT)
    for c in "重新":
        win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
    wait("dirty=1")
    time.sleep(0.3)
    v.command("save")
    wait("已保存")
    v.close()
    assert p.wait(6) == 0
assert "重新运行分析" in page.read_text()
print("edit", time.monotonic() - started)
with launch(out / "analysis.log", [app / lab.name]) as (p, wait):
    time.sleep(2)
    assert p.poll() is None, (out / "analysis.log").read_text()
    v = View(p, "NativeGui · Analysis")

    def shot(name):
        time.sleep(0.55)
        im = capture(v)
        im.resize((im.width // 2, im.height // 2)).save(out / (name + ".png"))
        return im

    source = shot("source")
    v.click(505, 713)
    time.sleep(0.28)
    v.click(145, 240)
    zoom = shot("zoom")
    region = tuple(round(c * v.scale) for c in (45, 285, 1050, 630))
    assert ImageChops.difference(source.crop(region), zoom.crop(region)).getbbox()
    v.click(270, 242)
    time.sleep(0.25)
    v.click(505, 713)
    time.sleep(0.28)
    v.click(965, 36)
    time.sleep(0.7)
    v.click(205, 169)
    spectrum = shot("spectrum")
    assert ImageChops.difference(spectrum.crop(region), zoom.crop(region)).getbbox()
    v.click(260, 169)
    shot("stft")
    v.click(315, 169)
    shot("eye")
    v.click(423, 169)
    shot("history")
    v.click(475, 168)
    shot("queue")
    before = time.monotonic()
    v.click(90, 247)
    summary = out / "analysis-batch.csv"
    while not summary.exists() and time.monotonic() - before < 8:
        time.sleep(0.03)
    print("batch", time.monotonic() - before)
    shot("batch")
    assert summary.is_file()
    with summary.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    assert {(r["id"], r["state"], r["valid"]) for r in rows} == {
        ("1", "completed", "16384"),
        ("2", "completed", "256"),
    }
    for metric, expected in (
        ("rms", [1.00166, 1.01634]),
        ("frequency", [1593.53, 1637.68]),
    ):
        values = [
            round(float(r["value"]), 5 if metric == "rms" else 2)
            for r in rows
            if r["metric"] == metric
        ]
        assert values == expected, values
    for i in (1, 2):
        for suffix in (".json", ".csv", ".html"):
            assert (out / f"analysis-{i}{suffix}").stat().st_size > 100
    v.click(535, 169)
    files = shot("files")
    v.click(185, 585)
    failure = shot("missing")
    feedback = tuple(round(x * v.scale) for x in (15, 740, 950, 777))
    assert ImageChops.difference(files.crop(feedback), failure.crop(feedback)).getbbox()
    v.click(80, 585)
    shot("export")
    assert (out / "analysis.json").is_file()
    v.click(185, 585)
    reopened = shot("reopened")
    header = tuple(round(x * v.scale) for x in (15, 70, 720, 103))
    assert ImageChops.difference(files.crop(header), reopened.crop(header)).getbbox()
    assert json.loads((out / "analysis-2.json").read_bytes())["format"] == 1
    v.close()
    assert p.wait(8) == 0
print("total", time.monotonic() - started)
