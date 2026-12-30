"""Windows acceptance for bounded native visual review. Uses a local mock proposal, never a provider."""

import argparse
import base64
import json
import os
import subprocess
import sys
import time
from pathlib import Path

from edit_run_automation import capture, connect
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--light", action="store_true")
parser.add_argument("--hold", type=int, default=0)
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
project = output / "project"
project.mkdir(exist_ok=True)
main = 'component Main { Panel Root { Padding: 12; Width: 480; Height: 320; TextBlock Title { Width: 40; Text: "Long title that is clipped"; Wrap: false; } Button Other { Text: "Keep"; Width: 100; Height: 36; on Click { script.keep(); } } TextBlock Bound { Text: script.caption; } } }'
(project / "Main.gui").write_text(main, encoding="utf-8")
(project / "Main.preview.json").write_text(
    json.dumps(
        {
            "width": 480,
            "height": 320,
            "dark": not args.light,
            "resources": {"script.caption": "Preserved binding"},
            "bindings": {
                "fields": {"script.caption": {"type": "string"}},
                "commands": {"keep": []},
            },
        }
    ),
    encoding="utf-8",
)
os.environ["STUDIO_BUILD"] = str(build)
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from agent_edits import Review
from agent_project import Project
from authoring import parse

command = [
    str(build / "simple-studio.exe"),
    "--project",
    str(project),
    "--entry",
    "Main.gui",
    "--automation",
    "m58-visual",
]
if args.light:
    command.append("--light")
env = dict(
    os.environ,
    XDG_STATE_HOME=str(output / "state"),
    XDG_CONFIG_HOME=str(output / "config"),
)
client = None
with (output / "studio.log").open("wb") as log:
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    try:
        client = connect(
            "m58-visual",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe",
            process,
        )
        (window,) = client.windows()

        def item(name):
            return window.find_one(automation_id=name)

        def state():
            return parse({}, workbench=str(project), scope="", inspect=True)

        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus" and "已显示" in n["name"]
                for n in s["nodes"]
            ),
            timeout=40,
        )
        window.find_one(name="视图", role="Button", visible=True).invoke()
        window.locator(name__contains="场景画板", visible=True).wait("visible").invoke()
        window.locator(automation_id="Artboards").wait("visible")
        for board in (0, 1):
            window.until(
                lambda s, board=board: any(
                    n["automation_id"] == "ArtboardState" + str(board)
                    and "当前批次" in n["name"]
                    for n in s["nodes"]
                ),
                timeout=50,
            )
        capture(window, output, "baseline-artboards")
        window.find_one(name="返回设计", role="Button", visible=True).invoke()
        window.locator(automation_id="Artboards").wait("hidden")
        window.locator(role="ListItem", name__contains="Title ·", visible=True).wait(
            "visible", timeout=20
        ).select()
        window.find_one(name="视图", role="Button", visible=True).invoke()
        window.locator(name__contains="限定视觉检查到当前选区", visible=True).wait(
            "visible"
        ).invoke()
        window.locator(automation_id="LayoutInspector").wait("visible")
        window.find_one(role="Button", name="返回画布", visible=True).invoke()
        window.locator(automation_id="LayoutInspector").wait("hidden")
        checked = state()["visual_check"]
        assert checked["current"] and checked["file"] == "Main.gui"
        assert len(checked["scenes"]) == 2 and all(
            s["current"] and not s["error"] for s in checked["scenes"]
        )
        source = Project(project, "")
        source.read("Main.gui")
        bad = Review(
            project,
            "",
            [
                {
                    "file": "Main.gui",
                    "before": 'Text: "Keep"',
                    "after": 'Text: "Changed"',
                    "reason": "Outside selection",
                }
            ],
            source.versions,
            True,
        )
        try:
            bad.preview()
        except ValueError as error:
            assert "超出" in str(error), str(error)
        else:
            raise AssertionError("out of region candidate accepted")
        print("out of region native candidate refused", flush=True)
        reference_file = output / "reference.png"
        Image.new("RGB", (240, 80), "#ccddee").save(reference_file)
        reference = {
            "name": "Explicit test reference",
            "data_url": "data:image/png;base64,"
            + base64.b64encode(reference_file.read_bytes()).decode(),
        }
        proposal = Review(
            project,
            "",
            [
                {
                    "file": "Main.gui",
                    "before": "Width: 40",
                    "after": "Width: 240",
                    "reason": "Allow the full caption",
                }
            ],
            source.versions,
            True,
            reference=reference,
        )
        print(proposal.preview(), flush=True)
        window.locator(automation_id="CandidateReview").wait("visible", timeout=15)
        window.until(
            lambda s: any(
                n["automation_id"] == "ApplyCandidate" and n["enabled"]
                for n in s["nodes"]
            ),
            timeout=45,
        )
        assert window.find_one(automation_id="CandidateReference").describe()["visible"]
        assert "本地布局规则" in item("CandidateTreeDiff").describe()["value"]
        capture(window, output, "visual-review")
        item("RejectCandidate").invoke()
        window.until(
            lambda _: (
                parse(
                    {},
                    workbench=str(project),
                    scope="",
                    candidate={"op": "status", "id": proposal.candidate},
                )["phase"]
                == "discarded"
            )
        )
        assert (project / "Main.gui").read_text(encoding="utf-8") == main
        assert state()["documents"]["Main.gui"]["text"] == main
        print(
            "reference shown, local rules shown, rejection leaves source and disk unchanged",
            flush=True,
        )
        fresh = Project(project, "")
        fresh.read("Main.gui")
        proposal = Review(
            project,
            "",
            [
                {
                    "file": "Main.gui",
                    "before": "Width: 40",
                    "after": "Width: 240",
                    "reason": "Allow the full caption",
                }
            ],
            fresh.versions,
            True,
            reference=reference,
        )
        proposal.preview()
        window.until(
            lambda s: any(
                n["automation_id"] == "ApplyCandidate" and n["enabled"]
                for n in s["nodes"]
            ),
            timeout=45,
        )
        item("ApplyCandidate").invoke()
        changed = main.replace("Width: 40", "Width: 240")
        window.until(lambda _: state()["documents"]["Main.gui"]["text"] == changed)
        assert (project / "Main.gui").read_text(encoding="utf-8") == main
        item("Undo").invoke()
        window.until(lambda _: state()["documents"]["Main.gui"]["text"] == main)
        item("Redo").invoke()
        window.until(lambda _: state()["documents"]["Main.gui"]["text"] == changed)
        proposal.preview()
        item("SaveCandidate").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "CandidateStatus" and "旧保存审批" in n["value"]
                for n in s["nodes"]
            )
        )
        assert (project / "Main.gui").read_text(encoding="utf-8") == main
        window.find_one(name="返回编辑", role="Button", visible=True).invoke()
        item("Undo").invoke()
        window.until(lambda _: state()["documents"]["Main.gui"]["text"] == main)
        window.find_one(name="视图", role="Button", visible=True).invoke()
        window.locator(name__contains="清除视觉检查范围", visible=True).wait(
            "visible"
        ).invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "PreviewStatus"
                and ("已显示" in n["name"] or "已保留控件" in n["name"])
                for n in s["nodes"]
            ),
            timeout=30,
        )
        fresh = Project(project, "")
        fresh.read("Main.gui")
        proposal = Review(
            project,
            "",
            [
                {
                    "file": "Main.gui",
                    "before": "Width: 40",
                    "after": "Width: 240",
                    "reason": "New local approval after replay",
                }
            ],
            fresh.versions,
            True,
            reference=reference,
        )
        proposal.preview()
        window.until(
            lambda s: any(
                n["automation_id"] == "ApplyCandidate" and n["enabled"]
                for n in s["nodes"]
            ),
            timeout=45,
        )
        item("ApplyCandidate").invoke()
        window.until(lambda _: state()["documents"]["Main.gui"]["text"] == changed)
        proposal.preview()
        item("SaveCandidate").invoke()
        window.until(
            lambda s: any(
                n["automation_id"] == "CandidateStatus" and "竞态" in n["value"]
                for n in s["nodes"]
            )
        )
        item("SaveCandidate").invoke()
        window.until(
            lambda _: (
                parse(
                    {},
                    workbench=str(project),
                    scope="",
                    candidate={"op": "status", "id": proposal.candidate},
                )["phase"]
                == "saved"
            ),
            timeout=30,
        )
        assert (project / "Main.gui").read_text(encoding="utf-8") == changed
        assert "script.keep();" in changed and "Text: script.caption;" in changed
        print("apply draft, whole undo/redo, explicit save: passed", flush=True)
        capture(window, output, "saved-review")
        window.locator(automation_id="CandidateReview").wait("hidden")
        window.find_one(name="视图", role="Button", visible=True).invoke()
        window.locator(name__contains="场景画板", visible=True).wait("visible").invoke()
        for board in (0, 1):
            window.until(
                lambda s, board=board: any(
                    n["automation_id"] == "ArtboardState" + str(board)
                    and "当前批次" in n["name"]
                    for n in s["nodes"]
                ),
                timeout=50,
            )
        capture(window, output, "saved-artboards")
        print(
            "360/760 dp scene rechecks passed with original event and binding",
            flush=True,
        )
        if args.hold:
            print("READY FOR VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold
            while time.monotonic() < end and not (output / "continue").exists():
                time.sleep(0.2)
        print("M58 Windows acceptance: passed", flush=True)
    except Exception:
        if client:
            try:
                capture(window, output, "failure")
            except Exception as error:  # noqa: BLE001 - Preserve the original test failure.
                print("capture error:", error, flush=True)
        raise
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
