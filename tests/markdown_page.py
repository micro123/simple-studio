"""Run one declarative help page through Studio's three built-in consumers."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def verify(directory):
    studio, author, preview = sys.argv[1:]
    project = directory / "project"
    project.mkdir()
    page = r"""component Main {
    Panel Root {
        Padding: 16;
        MarkdownView Help {
            Gap: 8;
            Markdown: "# 采样设置\n\n设置 **采样率** 后，按下 `Run` 开始采集。\n\n~~~cpp\nauto value = read(1);\n~~~\n\n![连接示意图](asset:probe)";
            WrapCode: true;
        }
    }
}"""
    (project / "Help.gui").write_text(page, encoding="utf-8")
    plan = dict(
        page="Help.gui",
        entry="Main",
        widths=[320, 520],
        height=300,
        font_family="Noto Sans CJK SC",
        font_size=16,
        languages={"en": {"title": "Help"}, "zh-CN": {"title": "说明"}},
        sample={"name": "guide", "error": ""},
        checks=[{"node": "Help"}],
    )
    fixture = project / "help.json"
    fixture.write_text(json.dumps(plan), encoding="utf-8")
    analysis = subprocess.check_output(
        [author], input=json.dumps({"pages": {"Help.gui": page}}).encode()
    )
    source = json.loads(analysis)["Help.gui"]
    assert not source["missing"] and any(
        r[0] == "MarkdownView" for r in source["references"]
    )

    shots, review = directory / "shots", directory / "review"
    subprocess.run(
        [studio, "--preview", fixture, "--snapshot", shots, "--snapshot-only"],
        check=True,
    )
    samples = json.loads((shots / "report.json").read_bytes())["samples"]
    assert len(samples) == 8 and all(
        s["ready"] and not s["diagnostics"] for s in samples
    )

    subprocess.run(
        [
            preview,
            "--snapshot",
            project,
            "--project",
            project,
            "--entry",
            "Help.gui",
            "--software",
            "--review-export",
            review,
        ],
        check=True,
    )
    nodes = json.loads((review / "view.json").read_bytes())["nodes"]
    reader = next(
        n for n in nodes if n["origin"]["type"] == "Simple.NativeGui.MarkdownView"
    )
    assert reader["has_layout"] and reader["bounds"]["height"] > 0
    frame = reader["bounds"]
    blocks = [n["bounds"] for n in nodes if n["parent"] == reader["id"]]
    assert len(blocks) == 4
    assert min(b["y"] for b in blocks) == frame["y"] + 12
    assert (
        max(b["y"] + b["height"] for b in blocks) == frame["y"] + frame["height"] - 12
    )
    assert all(
        b["x"] == frame["x"] + 12 and b["width"] == frame["width"] - 24 for b in blocks
    )
    assert {"Markdown", "WrapCode"} <= {p["name"] for p in reader["properties"]}


with tempfile.TemporaryDirectory() as work:
    os.environ.update(
        HOME=work,
        XDG_RUNTIME_DIR=work,
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
    )
    os.environ.pop("WAYLAND_DISPLAY", None)
    verify(Path(work))
