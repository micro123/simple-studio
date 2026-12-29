"""Native acceptance for component drafts, stable project folders and isolated previews."""

import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import subprocess
import sys
import time

from edit_run_automation import capture, connect
from native_gui_automation import Client

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--input-driver", type=Path, required=True)
parser.add_argument("--controller", type=Path, required=True)
parser.add_argument("--light", action="store_true")
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
os.environ["STUDIO_BUILD"] = str(build)
from agent_edits import Review
from authoring import parse


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def until(check):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        result = check()
        if result:
            return result
        time.sleep(0.08)
    raise TimeoutError("Expected native component state")


project = output / "project"
project.mkdir(exist_ok=True)
main = 'component Main { Panel Root { Flex: 1; Background: "#e7f2ef"; TextBlock { Text: "Original page"; } } }'
(project / "Main.gui").write_text(main)
files = {
    "parts/Status.gui": 'component Status { TextBlock Label { Text: "待发货"; } }',
    "parts/Rows.gui": 'import "Status.gui"; component Lamp { Row LampRow { Height: 60; Background: "#ffe2cd"; TextBlock { Text: "Lamp"; } Status {} } } component Chair { Row ChairRow { Height: 60; Background: "#dcf3ea"; TextBlock { Text: "Chair"; } Status {} } }',
    "Orders.gui": 'import "parts/Rows.gui"; component Header { TextBlock HeaderLabel { Text: "Header"; } }\n\ncomponent Orders { Panel OrdersRoot { Flex: 1; Background: "#f3f0fb"; Lamp {} Chair {} } }',
}
edits = [
    dict(file=name, before="", after=text, reason="创建复用组件")
    for name, text in files.items()
]
devtools = build / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools"
with ExitStack() as stack:
    log = stack.enter_context((output / "studio.log").open("wb"))
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    command = [
        str(build / "simple-studio"),
        "--project",
        str(project),
        "--entry",
        "Main.gui",
        "--automation",
        "component-review",
        "--verbose",
    ]
    if args.light:
        command.append("--light")
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    stack.callback(stop, process)
    client = connect("component-review", devtools, process)
    stack.callback(client.close)
    (window,) = client.windows()
    window.layout_stable()

    def control(command):
        return json.loads(
            subprocess.check_output(
                [str(args.controller.resolve()), "-s", env["ZCOMPSOCK"], command],
                env=env,
                text=True,
            )
        )

    output_name = next(
        item["name"] for item in control("get_outputs") if item["active"]
    )
    keyboard = subprocess.Popen(
        [str(args.input_driver.resolve()), output_name, "1440", "1000"],
        env=env,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
    )
    stack.callback(stop, keyboard)
    assert keyboard.stdout.readline().strip() == "ready"
    rect = next(
        item["rect"]
        for item in control("get_windows")
        if item["pid"] == process.pid and item["mapped"]
    )
    for command in (f"move {rect['x'] + 400} {rect['y'] + 200}", "down", "up"):
        keyboard.stdin.write(command + "\n")
        keyboard.stdin.flush()
        assert keyboard.stdout.readline().strip() == "ok"
    source = window.find_one(automation_id="source:Main.gui")
    source.focus()
    source.key(296, 2)
    window.locator(automation_id="PreviewStatus").wait(
        lambda n: "预览已显示" in n["value"], timeout=20
    )
    preview = connect("component-review-preview", devtools, process)
    stack.callback(preview.close)
    (page,) = preview.windows()
    page.locator(automation_id="Root").wait()
    window.find_one(automation_id="SplitView").invoke()
    window.layout_stable()

    def component_ready(name):
        try:
            with Client.connect(
                "component-review-preview", devtools=devtools
            ) as current:
                return any(
                    n["automation_id"] == name
                    for n in current.windows()[0].snapshot()["nodes"]
                )
        except (OSError, RuntimeError, ConnectionError):
            return False

    def preview_pid():
        children = (
            Path(f"/proc/{process.pid}/task/{process.pid}/children").read_text().split()
        )
        for child in children:
            try:
                command = Path(f"/proc/{child}/cmdline").read_bytes().split(b"\0")
            except FileNotFoundError:
                continue
            if command[0].endswith(b"/simple-studio-preview"):
                return child
        return None

    def stable_component(name):
        until(lambda: component_ready(name))
        worker = preview_pid()
        assert worker
        deadline = time.monotonic() + 1.5
        while time.monotonic() < deadline:
            assert preview_pid() == worker, "unchanged target restarted preview"
            assert component_ready(name), "component disappeared after becoming ready"
            time.sleep(0.1)

    # Keep an unsaved original document while the assistant creates other files.
    source = window.find_one(automation_id="source:Main.gui")
    source.focus()
    window.until(lambda _: source.describe()["text_input_ready"])
    source.key(268, 2)
    source.text("// keep draft\n")
    snapshot = parse({}, workbench=str(project), scope="", inspect=True)
    assert snapshot["documents"]["Main.gui"]["dirty"]
    draft = snapshot["documents"]["Main.gui"]["text"]
    review = Review(project, "", edits, {}, True)
    assert review.apply(review.preview()["ticket"]) is None
    window.find_one(automation_id="Explorer").invoke()
    capture(window, output, "files-refreshed")
    window.locator(role="Button", name__contains="Orders.gui").wait()
    window.locator(role="Button", name__contains="parts").wait()
    folder = window.find_one(role="Button", name__contains="parts")
    folder.select()
    window.find_one(automation_id="Files").focus()
    window.find_one(automation_id="Files").key(262)
    window.locator(role="Button", name__contains="Rows.gui").wait()
    before = [
        node["name"]
        for node in window.snapshot()["nodes"]
        if node["name"].startswith(("\ue60e", "\ue611", "\ue613"))
    ]
    window.find_one(role="Button", name__contains="Orders.gui").select()
    window.locator(automation_id="source:Orders.gui").wait()
    until(
        lambda: "OrdersRoot" in (output / "studio.log").read_text()
        or parse({}, workbench=str(project), scope="", inspect=True).get("active")
        == "Orders.gui"
    )
    until(lambda: component_ready("OrdersRoot"))
    order_source = window.find_one(automation_id="source:Orders.gui")
    # Imports and whitespace fall back to the file-named component. Both
    # directions of a selection use its start when it spans components.
    order_source.set_text_selection(1, 1)
    stable_component("OrdersRoot")
    gap = files["Orders.gui"].index("\n\n") + 1
    order_source.set_text_selection(gap, gap)
    stable_component("OrdersRoot")
    header = files["Orders.gui"].index("component Header") + len("component ")
    orders = files["Orders.gui"].index("component Orders") + len("component ")
    order_source.set_text_selection(header, orders)
    stable_component("HeaderLabel")
    order_source.set_text_selection(orders, header)
    stable_component("HeaderLabel")
    order_source.set_text_selection(1, 1)
    stable_component("OrdersRoot")
    after = [
        node["name"]
        for node in window.snapshot()["nodes"]
        if node["name"].startswith(("\ue60e", "\ue611", "\ue613"))
    ]
    assert before == after, (before, after)
    capture(window, output, "folders-orders")

    window.find_one(role="Button", name__contains="Rows.gui").select()
    row_source = window.locator(automation_id="source:parts/Rows.gui").wait()
    until(
        lambda: parse({}, workbench=str(project), scope="", inspect=True).get("active")
        == "parts/Rows.gui"
    )
    # The file has two components, neither named after the file.
    until(lambda: component_ready("LampRow"))
    source = window.find_one(automation_id="source:parts/Rows.gui")
    at = len(files["parts/Rows.gui"].split("component Chair")[0]) + len("component ")
    source.set_text_selection(at, at)
    until(lambda: component_ready("ChairRow"))
    window.find_one(automation_id="FitCanvas").invoke()
    until(lambda: "zoom=0." in (output / "studio.log").read_text())
    capture(window, output, "multicomponent-fit")
    narrow = json.loads((output / "multicomponent-fit.json").read_text())
    window.find_one(automation_id="Inspect").invoke()
    window.layout_stable()
    capture(window, output, "toolbar-wider")
    wide = json.loads((output / "toolbar-wider.json").read_text())
    for sample in (narrow, wide):
        commands = [
            node
            for node in sample["nodes"]
            if node["automation_id"] in ("ZoomOut", "ActualSize", "ZoomIn", "FitCanvas")
        ]
        assert len(commands) == 4
        assert len({tuple(node["bounds"][1::2]) for node in commands}) == 1
        assert commands[0]["bounds"][3] == 28
    overflow = [
        node
        for node in narrow["nodes"]
        if node["name"] == "更多" and node["has_layout"]
    ]
    assert (
        len(overflow) == 1
        and overflow[0]["bounds"][1::2] == commands[0]["bounds"][1::2]
    )
    window.find_one(automation_id="Inspect").invoke()
    state = parse({}, workbench=str(project), scope="", inspect=True)
    assert state["documents"]["Main.gui"]["text"] == draft
    assert (project / "Main.gui").read_text() == main

    # Untouched files disappear from the tree on undo without closing old drafts.
    extra = Review(
        project,
        "",
        [
            dict(
                file="parts/Unused.gui",
                before="",
                after="component Unused { TextBlock {} }",
                reason="撤销验收",
            )
        ],
        {},
        True,
    )
    extra.apply(extra.preview()["ticket"])
    window.locator(role="Button", name__contains="Unused.gui").wait()
    extra.apply(extra.preview()["ticket"])
    until(lambda: not window.find_all(role="Button", name__contains="Unused.gui"))
    assert window.find_all(role="Button", name__contains="Rows.gui")
    capture(window, output, "folders-after-undo")
print(
    "PASS: native file refresh, stable folders, retained expansion/draft, imported page, named multi-component preview and fit"
)
