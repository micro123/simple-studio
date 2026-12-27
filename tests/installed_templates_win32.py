"""Exercise the generated scripts, owned windows and native service in a relocated kit."""

import ctypes
import shutil
import os
import json
from pathlib import Path
import sys
import time
import uuid
from project_navigation_win32 import launch, View, capture

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
kit, out = (Path(x).resolve() for x in sys.argv[1:])
out.mkdir(parents=True)
os.environ.update(XDG_DATA_HOME=str(out / "data"), XDG_STATE_HOME=str(out / "state"))
sys.path.insert(0, str(kit / "tools"))
from native_gui_automation import Client
import studio_project as projects
import studio_release as release
from authoring import Plan

for lang in ("python", "lua"):
    for style in ("tool", "windows", "detail"):
        name = lang + "-" + style
        root = out / name
        projects.change(Plan(root), "new", [lang, style]).apply()
        endpoint = "template-" + uuid.uuid4().hex
        with launch(
            out / (name + ".log"),
            [projects.HOST, root, "--renderer", "software", "--automation", endpoint],
        ) as (proc, wait):
            wait('"kind":"automation"')
            with Client.connect(
                "studio." + style, endpoint, devtools=kit / "simple-native-devtools.exe"
            ) as client:
                w = client.windows()[0]

                def button(id):
                    w.locator(automation_id=id).wait("enabled").invoke()

                def result(value):
                    w.locator(automation_id="Result").wait(
                        lambda n: value in n["value"]
                    )

                view = View(proc, "Studio " + style.title())
                if style == "tool":
                    w.locator(automation_id="Source").wait().set_value("Demo 你好")
                    result("7")
                elif style == "detail":
                    button("Input")
                    result("48 kHz")
                    button("Output")
                    result("1 kHz")
                else:
                    button("Open")
                    end = time.monotonic() + 5
                    while len(client.windows()) < 2:
                        assert time.monotonic() < end, client.windows()
                        time.sleep(0.05)
                    child = next(v for v in client.windows() if v.id != w.id)
                    child.locator(automation_id="Finish").wait("enabled").invoke()
                    result("已完成")
                    capture(View(proc, "Details")).save(out / (name + "-details.png"))
                    child.locator(automation_id="Close").wait("enabled").invoke()
                capture(view).save(out / (name + ".png"))
            view.close()
            assert proc.wait(6) == 0
        print(name, "passed", flush=True)

root = out / "ledger"
projects.change(Plan(root), "new", ["mixed", "ledger"]).apply()
projects.change(Plan(root), "select", ["page", "Edit.gui"]).apply()
toolchain = out / "x64.cmake"
toolchain.write_text("set(CMAKE_CXX_COMPILER cl)\n")
projects.change(Plan(root), "select", ["toolchain", str(toolchain)]).apply()
assert json.loads((root / "studio.json").read_bytes())["sdk"] == "installed"
package = out / "package"
package.mkdir()
profile = json.loads((kit / "examples/windows-x64.json").read_bytes())
release.package(root, profile, package)
archive = Path(shutil.make_archive(str(out / "ledger-release"), "zip", package))
plan = out / "ledger.semantic.json"
plan.write_text(
    json.dumps(
        [
            {"op": "wait", "id": "Summary"},
            {"op": "invoke", "id": "Reconcile"},
            {"op": "wait", "id": "Add"},
        ]
    )
)
report = {}
deploy = out / "deploy"
deploy.mkdir()
release.deploy(archive, profile["version"], deploy, plan, "", True, report)
assert len(report["runs"]) == 2 and report["status"] == "pass"
print("mixed ledger passed")
