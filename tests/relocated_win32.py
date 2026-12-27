"""First project from a relocated installation, using only the bundled runtime."""

import ctypes
import json
import os
import shutil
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

    books = shutil.copytree(binary / "examples/books", parent / "账本 工程")
    invoke("pack", books)
    releases = books / "build-release-windows"
    package = (
        releases
        / (releases / "latest.txt").read_text(encoding="utf8")
        / "application.zip"
    )
    with zipfile.ZipFile(package) as app:
        assert app.read("python314.zip") == (binary / "python314.zip").read_bytes()
        assert not any(name.startswith("Lib/site-packages/") for name in app.namelist())
    sp.run(
        [
            binary / "python.exe",
            "-B",
            binary / "tools/studio_release.py",
            "deploy",
            package,
            "--version",
            "1.0.0",
            "--restart",
            "--out",
            parent / "账本 运行",
        ],
        check=True,
        timeout=60,
    )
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
    # Exercise the installed project launcher with real windows and verbose diagnostics.
    sys.path.insert(0, str(binary / "tools"))
    import studio_project as projects

    def preview(args, directory):
        profile = json.loads((directory / "Main.preview.json").read_bytes())
        assert "refresh" in profile["bindings"]["commands"]
        with launch(parent / "minimal.log", [*args, "--verbose"]) as (process, wait):
            wait("预览已显示")
            window = View(process, "Simple Studio - Project")
            window.close()
            return process.wait(6)

    projects.run_child = preview
    for kind, entry in (("python", "model.py"), ("lua", "model.lua")):
        compact = parent / kind
        invoke("new", compact, kind, "blank")
        invoke("event", compact, "Another", "refresh")
        assert len(list(compact.iterdir())) == 3
        if kind == "python":
            debug = sp.run(
                [
                    binary / "python.exe",
                    "-B",
                    binary / "tools/debug_action.py",
                    compact,
                    "increment",
                    "0",
                    "[]",
                ],
                input=b"continue\n",
                capture_output=True,
                check=True,
                timeout=10,
            )
            assert b"STUDIO_DEBUG " in debug.stdout and b"self.count" in debug.stdout
        script = compact / entry
        marker = parent / "executed"
        prefix = (
            "open(" + repr(str(marker)) + ",'w').close()\n"
            if kind == "python"
            else "io.open([[" + str(marker) + ']], "w"):close()\n'
        )
        script.write_bytes(prefix.encode() + script.read_bytes())
        assert projects.launch(projects.Plan(compact), "preview") == 0
        assert not marker.exists() and not (compact / "Main.preview.json").exists()
    os.chdir(archive.parent)
print(
    "Embedded Python books release and restart passed. Relocated Lua create, edit, preview, increment twice and reopen plus both three-file previews passed"
)
