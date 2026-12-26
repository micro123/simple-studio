"""Reload scripts inside the same trusted app host and recover after bad edits."""

import ctypes
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build = Path(sys.argv[1]).resolve()
python = Path(sys.argv[2]).resolve()
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
os.environ.update(
    PYTHONHOME=str(python.parent),
    PYTHONUTF8="1",
    PATH=str(python.parent) + os.pathsep + str(build) + os.pathsep + os.environ["PATH"],
)
for lang in ["lua", "py"]:
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        root = shutil.copytree(
            Path(__file__).resolve().parents[1] / "examples/counter", Path(tmp) / "test"
        )
        manifest = root / "app.json"
        cfg = json.loads(manifest.read_bytes())
        cfg["script"]["entry"] = "counter." + lang
        manifest.write_text(json.dumps(cfg))
        entry = root / cfg["script"]["entry"]
        original = entry.read_text()
        args = [
            host,
            root,
            "--renderer",
            "software",
            "--watch-pages",
            "--watch-script",
            "--diagnostics",
            "--observe",
            "count",
        ]
        refused = subprocess.run(args, timeout=8, capture_output=True)
        assert refused.returncode and b".studio-live" in refused.stderr
        grant = root / ".studio-live"
        grant.touch()
        with launch(build / f"reload-{lang}.log", args) as (p, wait):
            wait("Main.gui v1")
            v = View(p, "Studio Counter")
            time.sleep(0.8)

            def click(n):
                v.click(100, 143)
                wait(f'"name":"count","value":{n}')
                time.sleep(0.3)

            click(1)
            entry.write_text("this is broken (")
            wait("Live script rejected")
            click(2)
            entry.write_text(original.replace("+ 1", "+ 5").replace("+= 1", "+= 5"))
            wait("Live script updated")
            time.sleep(0.6)
            click(7)
            capture(v).save(build / f"reload-{lang}.png")
            grant.unlink()
            wait("Live pages revoked")
            entry.write_text(original)
            time.sleep(0.6)
            click(12)
            v.close()
            assert p.wait(8) == 0


# Launch through the real project window and edit the original project.
from types import SimpleNamespace

import win32gui

base = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(dir=build) as tmp:
    project = Path(tmp) / "project"
    os.environ.update(
        STUDIO_BUILD=str(build),
        STUDIO_TOOLS=str(base / "tools"),
        STUDIO_PYTHON=str(python),
        STUDIO_ROOT=str(project),
        STUDIO_PAGE="Main.gui",
        XDG_STATE_HOME=tmp,
    )
    subprocess.run(
        [
            python,
            "-B",
            base / "tools/studio_project.py",
            "new",
            project,
            "python",
            "blank",
            "--apply",
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    assert not win32gui.FindWindow(None, "Studio Application")
    with launch(
        build / "watch-center.log",
        [host, base / "ui/project", "--renderer", "software"],
    ) as (p, wait):
        time.sleep(1.3)
        center = View(p, "Simple Studio - Projects")
        center.click(760, 41)
        time.sleep(2.3)
        capture(center).save(build / "live-center.png")
        window = win32gui.FindWindow(None, "Studio Application")
        assert window
        view = SimpleNamespace(window=window)
        original = capture(view)
        page = project / "Main.gui"
        page.write_text(page.read_text().replace("New application", "Page change"))
        time.sleep(1.7)
        changed = capture(view)
        assert original.tobytes() != changed.tobytes()
        entry = project / "model.py"
        entry.write_text(entry.read_text() + '\n    testFlag = "RELOAD"\n')
        time.sleep(1.7)
        page.write_text(page.read_text().replace("script.phase", "script.testFlag"))
        time.sleep(1.6)
        after = capture(view)
        after.save(build / "live-application.png")
        assert after.tobytes() != changed.tobytes()
        assert not (project / ".studio-live").exists()
        center.close()
        assert p.wait(6) == 0
        assert not win32gui.IsWindow(window)
