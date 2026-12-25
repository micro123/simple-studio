"""Edit a disposable copy of the actual shell, rebuild its UI target and reopen."""

import ctypes
import shutil
import subprocess as sp
import sys
from pathlib import Path
import time
import win32con as key
from project_navigation_win32 import View, launch, capture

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
    view.press(key.VK_RIGHT)
    view.press(key.VK_RIGHT)
    view.space()
    wait("dirty=1")
    view.command("save")
    wait("已保存")
    view.close()
    assert proc.wait(6) == 0
saved = page.read_bytes()
assert saved != original and saved.replace(b" ", b"") == original.replace(b" ", b"")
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
    capture(view).save(work / "reopen.png")
    view.close()
    assert proc.wait(6) == 0
