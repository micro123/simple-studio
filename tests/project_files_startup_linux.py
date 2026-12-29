"""Verify project directory rows and design-tools workspace restoration on Linux."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess

from edit_run_automation import capture, connect


def run(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    project = output / "project"
    project.mkdir(exist_ok=True)
    fixtures = {
        "Main.gui": 'component Main { TextBlock { Text: "Main"; } }',
        "Settings.gui": 'component Settings { TextBlock { Text: "Settings"; } }',
        "model.lua": 'return { title = "Fixture" }',
        "app.json": '{}',
        "startup.xml": '<startup/>',
        "native/service.cpp": 'int value() { return 1; }',
        "native/CMakeLists.txt": '# fixture',
        "config.toml": '[fixture]',
    }
    for name, text in fixtures.items():
        path = project / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    for name in ["build/ignored.cpp", ".git/ignored.py", "node_modules/ignored.js"]:
        path = project / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("ignored")
    doc = "doc-" + hashlib.sha256(b"Main.gui").hexdigest()
    layout = {
        "format": "libsimple.native-gui.dock", "main": "main", "hidden": [], "returns": [],
        "hosts": [{"id": "main", "owner": None, "floating": None, "sidebars": [[], [], [], []],
                   "root": {"kind": "split", "id": "studio", "axis": "horizontal", "weights": [.25, .75],
                            "children": [
                                {"kind": "tabs", "id": "files", "central": False,
                                 "panes": ["project", "outline", "design-tools", "properties"], "active": "project"},
                                {"kind": "tabs", "id": "editors", "central": True,
                                 "panes": [doc], "active": doc}]}}],
    }
    workspace = output / "restore.workspace"
    workspace.write_text(
        json.dumps(
            {
                "format": "simple-studio.workspace",
                "project": str(project),
                "entry": "Main.gui",
                "host": "",
                "candidate": "",
                "light": False,
                "active": "Main.gui",
                "documents": ["Main.gui"],
                "layout": layout,
            }
        )
    )
    env = dict(os.environ, XDG_STATE_HOME=str(output / "state"),
               XDG_CONFIG_HOME=str(output / "config"), LIBSIMPLE_PLATFORM_BACKEND="x11")
    if args.resume_last:
        state = output / "state/simple-studio"
        state.mkdir(parents=True, exist_ok=True)
        (state / "last.json").write_text(json.dumps(str(workspace)))
    client = None
    with (output / "studio.log").open("wb") as log:
        process = subprocess.Popen([str(args.studio.resolve()), *([] if args.resume_last else ["--workspace", str(workspace)]),
                                    "--automation", "studio-files-startup"],
                                   env=env, stdout=log, stderr=log, start_new_session=True)
        try:
            client = connect("studio-files-startup", args.devtools.resolve(), process)
            (window,) = client.windows()
            subprocess.run(["xdotool", "search", "--pid", str(process.pid), "--name", "Simple Studio",
                            "windowfocus", "--sync"], env=env, check=True, timeout=5)
            window.layout_stable()
            # Restore leaves the tools pane present and then explicitly select project files.
            if not window.find_one(automation_id="Files").describe()["visible"]:
                window.find_one(automation_id="Explorer").click()
            window.locator(automation_id="Files").wait("visible")
            capture(window, output, "files-restored")
            for name in ["Settings.gui", "model.lua", "app.json", "startup.xml", "native/service.cpp"]:
                rows = [n for n in window.snapshot()["nodes"] if n["role"] == "ListItem" and n["name"].endswith(name)]
                assert len(rows) == 1, (name, rows)
                print("opening", name, flush=True)
                window.find_one(node=rows[0]["node"]).click()
                try:
                    if name.endswith(".gui"):
                        window.locator(automation_id="Artboard").wait("visible")
                        window.find_one(automation_id="SplitView").invoke()
                    window.locator(automation_id="source:" + name).wait("visible")
                except TimeoutError:
                    capture(window, output, "open-failed")
                    raise
                # Opening source can activate the tools tab; reselect the project pane.
                if not window.find_one(automation_id="Files").describe()["visible"]:
                    window.find_one(automation_id="Explorer").click()
            capture(window, output, "files-opened")
            sample = window.snapshot()
            names = [n["name"] for n in sample["nodes"] if n["role"] == "ListItem"]
            assert not any("ignored" in name for name in names), names
            assert process.poll() is None
            print("workspace restore, directory listing, unopened documents and exclusions passed", flush=True)
        finally:
            if client:
                client.close()
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(5)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait(5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--resume-last", action="store_true")
    run(parser.parse_args())
