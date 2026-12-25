"""Exercise a disposable Studio copy of the real signal analysis page."""

import ctypes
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
out.mkdir(parents=True)
app = out / "analysis"
app.mkdir()
page = app / "native-gui/AnalysisWorkbench.gui"
page.parent.mkdir()
shutil.copy2(lab.parent / "native-gui" / page.name, page)
shutil.copy2(lab, app / lab.name)
import os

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
    v.click(145, 240)
    zoom = shot("zoom")
    region = tuple(round(c * v.scale) for c in (45, 285, 1050, 630))
    assert ImageChops.difference(source.crop(region), zoom.crop(region)).getbbox()
    v.click(270, 242)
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
    v.close()
    assert p.wait(8) == 0
