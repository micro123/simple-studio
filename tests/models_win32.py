"""Exercise both embedded model implementations through the Windows application host."""

import ctypes
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

from project_navigation_win32 import View, capture, launch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from diagnostics import Diagnostics

ctypes.windll.user32.SetProcessDPIAware()
build = Path(sys.argv[1]).resolve()
os.environ["PATH"] = str(build) + os.pathsep + os.environ["PATH"]
host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
for language in ("lua", "py"):
    with tempfile.TemporaryDirectory(dir=build) as temp:
        project = shutil.copytree(ROOT / "examples/counter", Path(temp) / "counter")
        manifest = project / "app.json"
        app = json.loads(manifest.read_bytes())
        app["script"]["entry"] = "counter." + language
        manifest.write_text(json.dumps(app))
        log = build / f"model-{language}.log"
        with launch(
            log, [host, project, "--diagnostics", "--observe", "count,phase"]
        ) as (process, wait):
            wait("Timer ready")
            view = View(process, "Studio Counter")
            for n in (1, 2, 3):
                time.sleep(0.25)
                if n == 3:
                    view.press(0x20)
                else:
                    view.click(90, 137)
                for _ in range(60):
                    time.sleep(0.08)
                    diag = Diagnostics(project)
                    diag.feed(log.read_bytes())
                    assert not diag.error, diag.error
                    if diag.values.get("count") == n:
                        break
                assert diag.values.get("count") == n, diag.values
            assert diag.values.get("phase") == "Timer ready"
            time.sleep(0.2)
            capture(view).save(build / f"model-{language}.png")
            print(language, diag.values)
