"""Edit a disposable copy of the actual shell, rebuild its UI target and reopen."""

import ctypes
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
studio, work = map(lambda x: Path(x).resolve(), sys.argv[1:])
root = work / "studio"
root.mkdir(parents=True)
repo = Path(__file__).resolve().parents[1]
shutil.copytree(repo / "ui", root / "ui")
shutil.copy(repo / "cmake/StudioShell.cmake", root)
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
# Use the repository's exact UI staging commands without compiling another SDK.
(root / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 3.24)
project(shell NONE)
add_executable(simple-studio IMPORTED)
set_target_properties(simple-studio PROPERTIES IMPORTED_LOCATION "${CMAKE_BINARY_DIR}/simple-studio.exe")
include(StudioShell.cmake)
""")
build = work / "build"
sp.run(["cmake", "-G", "Ninja", "-S", root, "-B", build], check=True)
sp.run(["cmake", "--build", build, "--target", "studio-ui"], check=True)
assert (build / "ui/Workbench.gui").read_bytes() == saved
with launch(
    work / "reopen.log",
    [studio, "--project", build / "ui", "--entry", page.name, "--verbose"],
) as (proc, wait):
    wait("file=Workbench.gui")
    view = View(proc, "Simple Studio - Project")
    view.press(key.VK_F7)
    wait("预览已显示")
    time.sleep(0.45)
    hwnd, _ = preview_window(work / "reopen.log", "Simple Studio - Project")
    image = capture(SimpleNamespace(window=hwnd))
    image.save(work / "reopen.png")
    assert sum(n for n, c in image.getcolors(1000000) if c == (23, 67, 71)) > 2000
    view.close()
    assert proc.wait(6) == 0
