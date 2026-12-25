"""Start C++ service scenarios against the linked plugins in disposable packages."""

import ctypes
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time
from project_navigation_win32 import launch, View

ctypes.windll.user32.SetProcessDPIAware()
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import studio_project as projects
from authoring import Plan

build = Path(sys.argv[1]).resolve()
os.environ["PATH"] = str(build) + os.pathsep + os.environ["PATH"]
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
for kind in ("scope", "lua", "python", "overflow"):
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        project = Path(tmp)
        projects.change(
            Plan(project), "new", ["mixed", "dashboard" if kind == "scope" else "blank"]
        ).apply()
        shutil.copy2(build / projects.MODULE, project)
        if kind in ("python", "overflow"):
            for file in ("app.json", "assets.json"):
                path = project / file
                path.write_text(path.read_text().replace("model.lua", "model.py"))
            (project / "model.py").write_text(
                """from simple import Model, action
class Example(Model):
    count = 0
    phase = "Ready"
    @action
    async def increment(self):
        self.count = await self.call_service("counter.math", "increment", VALUE)
""".replace("VALUE", "9223372036854775807" if kind == "overflow" else "41")
            )
        log = build / f"service-{kind}.log"
        with launch(
            log,
            [host, project, "--diagnostics", "--observe", "phase,count,action,stats"],
        ) as (proc, wait):
            wait('"kind":"frame"')
            time.sleep(0.35)
            if kind == "scope":
                main = View(proc, "Studio Scope")
                wait("Frame 2 ")
                main.click(524, 44)
                wait('"value":"Start"')
                time.sleep(0.3)
                main.click(524, 44)
                wait('"value":"Pause"')
            else:
                main = View(proc, "Studio Application")
                main.click(90, 84)
                wait(
                    {
                        "lua": "C++ result",
                        "python": '"value":42',
                        "overflow": '"failed":true',
                    }[kind]
                )
            main.close()
            assert proc.wait(timeout=6) == 0
            print(kind, "passed")
