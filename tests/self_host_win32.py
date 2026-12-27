"""Edit a disposable copy of the actual shell, build and run a new Studio executable."""

import ctypes
import os
import shutil
import subprocess as sp
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch
from project_preview_win32 import preview_window

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio, work = map(lambda x: Path(x).resolve(), sys.argv[1:3])
started = time.monotonic()
root = work / "studio"
root.mkdir(parents=True)
repo = Path(__file__).resolve().parents[1]
shutil.copytree(repo / "ui", root / "ui")
page = root / "ui/Workbench.gui"
original = page.read_bytes()
args = [studio, "--project", page.parent, "--entry", page.name, "--verbose"]
with launch(work / "edit.log", args) as (proc, wait):
    wait("file=Workbench.gui")
    view = View(proc, "Simple Studio - Project")
    time.sleep(0.45)
    view.click(417, 138)
    view.press(key.VK_HOME)
    view.press(key.VK_DOWN)
    view.press(key.VK_DOWN)
    view.press(key.VK_HOME)
    for _ in range(len('    Background: resource("dark") ? "#')):
        view.press(key.VK_RIGHT)
    for _ in range(6):
        view.press(key.VK_DELETE)
    for ch in "174347":
        win32gui.PostMessage(view.window, key.WM_CHAR, ord(ch), 1)
    end = original.index(b"1c2029") + 6
    wait(f"range={end}-{end} history=0 dirty=1")
    view.command("undo")
    wait(f"range={end - 1}-{end - 1} history=0 dirty=1")
    view.command("redo")
    wait(f"range={end}-{end} history=0 dirty=1")
    view.command("save")
    wait("已保存")
    view.close()
    assert proc.wait(6) == 0
saved = page.read_bytes()
assert saved == original.replace(b"#1c2029", b"#174347", 1)
print("edit", time.monotonic() - started, flush=True)
build = work / "build"
for folder in ("cmake", "src", "preview_host"):
    shutil.copytree(repo / folder, root / folder)
shutil.copy2(repo / "CMakeLists.txt", root)
sp.run(
    [
        "cmake",
        "-G",
        "Ninja",
        "-S",
        root,
        "-B",
        build,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DBUILD_TESTING=OFF",
        "-DSTUDIO_LIBSIMPLE_SOURCE_DIR=",
        "-Dlibsimple_DIR=" + os.environ["STUDIO_SDK"],
        *sys.argv[3:],
    ],
    check=True,
)
sp.run(["cmake", "--build", build, "--target", "simple-studio", "-j", "4"], check=True)
print("build", time.monotonic() - started, flush=True)
assert (build / "ui/Workbench.gui").read_bytes() == saved
with launch(
    work / "reopen.log",
    [
        build / "simple-studio.exe",
        "--project",
        build / "ui",
        "--entry",
        page.name,
        "--verbose",
    ],
) as (proc, wait):
    wait("file=Workbench.gui")
    view = View(proc, "Simple Studio - Project")
    time.sleep(0.35)
    shell = capture(view)
    shell.save(work / "candidate.png")
    assert sum(n for n, c in shell.getcolors(1000000) if c == (23, 67, 71)) > 2000
    view.press(key.VK_F7)
    wait("预览已显示")
    time.sleep(0.45)
    hwnd, _ = preview_window(work / "reopen.log", "Simple Studio - Project")
    image = capture(SimpleNamespace(window=hwnd))
    image.save(work / "reopen.png")
    assert sum(n for n, c in image.getcolors(1000000) if c == (23, 67, 71)) > 2000
    view.close()
    assert proc.wait(6) == 0
assert (repo / "ui/Workbench.gui").read_bytes() == original
print("launch and preview", time.monotonic() - started)
