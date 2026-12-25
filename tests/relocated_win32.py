"""First project from a relocated installation, using only the bundled runtime."""

import ctypes
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time
import zipfile
import win32con as key
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
archive = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="独立 工作台 ") as tmp:
    parent = Path(tmp)
    with zipfile.ZipFile(archive) as z:
        z.extractall(parent)
    binary = parent / archive.stem / "bin"
    project = parent / "计数 示例"
    os.chdir(parent)
    os.environ.update(
        PATH=str(Path(os.environ["SystemRoot"]) / "System32"),
        PYTHONUTF8="1",
        STUDIO_BUILD="Z:/absent",
        STUDIO_SDK="Z:/missing",
        XDG_STATE_HOME=str(parent / "state"),
    )
    tool = [binary / "python.exe", "-B", binary / "tools/studio_project.py"]

    def invoke(*args):
        sp.run([*tool, *args, "--apply"], check=True, stdout=sp.DEVNULL)

    invoke("new", project, "lua", "dashboard")
    invoke("replace", project, "Increment", "Add one")
    assert '"Add one"' in (project / "Main.gui").read_text(encoding="utf8")
    state = parent / "app.workspace"
    studio = binary / "simple-studio.exe"
    with launch(
        parent / "editor.log",
        [
            studio,
            "--project",
            project,
            "--entry",
            "Main.gui",
            "--workspace",
            state,
            "--verbose",
        ],
    ) as (p, wait):
        wait("file=Main.gui")
        view = View(p, "Simple Studio - Project")
        view.press(key.VK_F7)
        wait("预览已显示")
        view.close()
        assert p.wait(6) == 0
    app = json.loads((project / "app.json").read_bytes())
    with launch(
        parent / "app.log",
        [
            binary / "simple-app-host.exe",
            project,
            "--renderer",
            "software",
            "--diagnostics",
            "--observe",
            "count",
        ],
    ) as (p, wait):
        wait('"name":"on_start"')
        time.sleep(0.65)
        view = View(p, app["windows"][0]["title"])
        for i in (1, 2):
            view.click(94, 140)
            wait(f'"name":"count","value":{i}')
            time.sleep(0.25)
        view.close()
        assert p.wait(6) == 0
    with launch(parent / "reopen.log", [studio, "--workspace", state, "--verbose"]) as (
        p,
        wait,
    ):
        wait("file=Main.gui")
        view = View(p, "Simple Studio - Project")
        view.close()
        assert p.wait(6) == 0
    os.chdir(archive.parent)
print("Relocated Lua create, edit, preview, increment twice and reopen passed")
