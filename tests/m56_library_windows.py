"""Windows acceptance for the project component and design-system library."""

import argparse
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

from edit_run_automation import capture, connect, write_text

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--light", action="store_true")
parser.add_argument("--hold", type=int, default=0)
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
project = output / "project"
shutil.copytree(
    Path(__file__).parent / "fixtures/design-library", project, dirs_exist_ok=True
)
theme = {
    "light": {"ink": "#122334", "space": 12},
    "dark": {"ink": "#edf2ff", "space": 12},
    "assets": {},
}
(project / "theme.json").write_text(json.dumps(theme), encoding="utf-8")
(project / "Main.preview.json").write_text(
    json.dumps(
        {"width": 760, "height": 560, "theme": "theme.json", "dark": not args.light}
    ),
    encoding="utf-8",
)
(project / "Second.preview.json").write_text(
    json.dumps(
        {
            "width": 520,
            "height": 360,
            "dark": not args.light,
            "resources": {"caption": "Bound caption"},
        }
    ),
    encoding="utf-8",
)
env = dict(
    os.environ,
    XDG_STATE_HOME=str(output / "state"),
    XDG_CONFIG_HOME=str(output / "config"),
)
command = [
    str(build / "simple-studio.exe"),
    "--project",
    str(project),
    "--entry",
    "Main.gui",
    "--automation",
    "m56-library",
]
if args.light:
    command += ["--light"]
client = None
with (output / "studio.log").open("wb") as log:
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    try:
        client = connect(
            "m56-library",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (window,) = client.windows()

        def item(name):
            return window.find_one(automation_id=name)

        def library(query):
            if not window.find_all(automation_id="DesignLibrary", visible=True):
                window.find_one(name="视图", role="Button", visible=True).invoke()
                window.locator(name="组件与设计系统", visible=True).wait(
                    "visible"
                ).invoke()
                window.locator(automation_id="DesignLibrary").wait(
                    "visible", timeout=15
                )
            write_text(window, item("LibrarySearch"), query)
            window.layout_stable()
            print(item("LibraryDetails").describe()["name"], flush=True)

        window.locator(automation_id="PreviewStatus").wait("visible", timeout=20)
        time.sleep(1)
        library("Card")
        assert "caption" in item("LibraryDetails").describe()["name"]
        capture(window, output, "components")
        item("LibraryPreview").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "LibraryStatus"
                and ("当前冻结" in n["name"] or "失败" in n["name"])
                for n in s["nodes"]
            ),
            timeout=35,
        )
        print("thumbnail:", item("LibraryStatus").describe()["name"], flush=True)
        assert "当前冻结" in item("LibraryStatus").describe()["name"]
        capture(window, output, "thumbnail")
        library("Unused")
        assert "Unused.gui" in item("LibraryDetails").describe()["name"]
        item("LibraryInsert").invoke()
        window.locator(automation_id="DesignLibrary").wait("hidden")
        window.until(
            lambda s: any(
                n["automation_id"] == "source:Main.gui"
                and 'import "Unused.gui"' in n["value"]
                for n in s["nodes"]
            ),
            timeout=15,
        )
        assert 'import "Unused.gui"' not in (project / "Main.gui").read_text(
            encoding="utf-8"
        )
        print("insert unimported component and import into draft: passed", flush=True)
        item("Undo").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "source:Main.gui"
                and 'import "Unused.gui"' not in n["value"]
                for n in s["nodes"]
            )
        )
        print("whole insertion undo: passed", flush=True)
        library("space")
        write_text(window, item("LibraryParameters"), "18")
        item("LibraryInsert").invoke()
        window.locator(automation_id="source:theme.json").wait("visible")
        assert json.loads((project / "theme.json").read_text())["light"]["space"] == 12
        print("token draft leaves disk unchanged: passed", flush=True)
        capture(window, output, "token-draft")
        window.find_one(
            role="Button", value__contains="Main.gui", name__contains="Dock tab"
        ).invoke()
        window.until(
            lambda s: any(n["visible"] and n["name"] == "可见性" for n in s["nodes"]),
            timeout=15,
        )
        assert not any(
            n["visible"] and n["name"] == "可见性 · Visibility"
            for n in window.snapshot()["nodes"]
        )
        capture(window, output, "property-labels")
        print("localized property labels: passed", flush=True)
        library("Card")
        details = item("LibraryDetails").describe()["name"]
        assert "Main.gui" in details and "Second.gui" in details
        item("LibraryDefinition").invoke()
        window.locator(automation_id="DesignLibrary").wait("hidden")
        item("CodeView").invoke()
        editor = window.locator(automation_id="source:Shared.gui").wait("visible")
        original = (project / "Shared.gui").read_text(encoding="utf-8")
        changed = original.replace("Text: caption;", "Text: caption; FontSize: 18;")
        assert changed != original
        write_text(window, editor, changed)
        window.until(lambda _: editor.describe()["value"] == changed)
        item("Undo").invoke()
        window.until(lambda _: editor.describe()["value"] == original)
        item("Redo").invoke()
        window.until(lambda _: editor.describe()["value"] == changed)
        assert (project / "Shared.gui").read_text(encoding="utf-8") == original
        assert 'caption: "Override"' in (project / "Main.gui").read_text(
            encoding="utf-8"
        )
        assert 'caption: resource("caption")' in (project / "Second.gui").read_text(
            encoding="utf-8"
        )
        item("Save").invoke()
        window.until(
            lambda _: (project / "Shared.gui").read_text(encoding="utf-8") == changed
        )
        capture(window, output, "shared-saved")
        print(
            "cross-page impact, shared edit undo/redo and explicit save passed",
            flush=True,
        )
        if args.hold:
            print("READY FOR VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold
            while time.monotonic() < end and not (output / "continue").exists():
                time.sleep(0.2)
        print("M56 acceptance: passed", flush=True)
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)

for page in ("Main.gui", "Second.gui"):
    target = output / ("saved-" + Path(page).stem)
    target.mkdir(exist_ok=True)
    with (output / ("saved-" + page + ".log")).open("wb") as log:
        subprocess.run(
            [
                build / "simple-studio-preview.exe",
                "--snapshot",
                project,
                "--project",
                project,
                "--entry",
                page,
                "--review-export",
                target,
            ],
            stdout=log,
            stderr=log,
            check=True,
            timeout=40,
        )
    nodes = json.loads((target / "view.json").read_bytes())["nodes"]
    labels = [n for n in nodes if n["origin"]["name"] == "Label"]
    assert labels and all(n["style"]["font_size"] == 18 for n in labels)
print(
    "saved shared definition reloaded on both pages, bindings and overrides preserved",
    flush=True,
)
