"""Check a frozen page, real frame metrics and selection on a private X11 display."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from layout_baseline import launch, wait_for
from x11_matrix import parse_args


def exercise(args, directory):
    env = dict(
        os.environ,
        XDG_RUNTIME_DIR=str(directory),
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    fixture = Path(args.fixture).resolve()
    plan = json.loads(fixture.read_text())
    base = (
        [args.studio, "--verbose"] + (["--light"] if args.light else []) + ["--preview"]
    )
    log = directory / "preview.log"

    def xdo(*commands):
        return subprocess.check_output(
            ["xdotool", *map(str, commands)], env=env, text=True
        ).strip()

    def expect(index, check):
        want = f"preview selected={index} check={check} "
        wait_for(
            ui,
            lambda: (
                log.read_text().splitlines()[-1].startswith(want)
                if log.stat().st_size
                else False
            ),
            log,
        )

    def shot(name):
        if args.output:
            args.output.mkdir(exist_ok=True, parents=True)
            time.sleep(0.2)
            subprocess.run(
                ["import", "-window", window, args.output / (name + ".png")],
                env=env,
                check=True,
            )

    def click(x, y):
        xdo("mousemove", "--window", window, x * args.scale, y * args.scale, "click", 1)

    def results():
        return [
            json.loads(line)
            for line in log.read_text().splitlines()
            if line.startswith("{")
        ]

    with launch(base + [fixture], log, env) as ui:
        expect(0, 0)
        records = results()
        assert len(records) == 8
        for i, r in enumerate(records):
            assert r["index"] == i and r["width"] == plan["widths"][i // 4]
            assert r["language"] == ("zh-CN" if i & 2 else "en") and r["dark"] == bool(
                i & 1
            )
            assert (
                r["same_tree"]
                and not r["review"]
                and r["language_pixels"] > 0
                and r["theme_pixels"] > 0
            ), r
            assert r["language_pixels"] == records[i ^ 2]["language_pixels"]
            assert r["theme_pixels"] == records[i ^ 1]["theme_pixels"]
            title, summary, path = r["checks"]
            assert [title["kind"], summary["kind"], path["kind"]] == [
                "overflow" if i < 2 else "fit",
                "expected",
                "scroll",
            ], r
            assert (
                title["line"] == 4
                and title["file"].endswith(plan["page"])
                and title["column"] == 9
            )
            assert (title["width"] > title["available"]) == (i < 2)
            assert title["width"] == records[i ^ 4]["checks"][0]["width"]
            assert summary["width"] == records[0]["checks"][1]["width"]
        window = xdo("search", "--onlyvisible", "--name", "^Simple Studio - Preview$")
        xdo("windowfocus", window)
        shot("narrow")
        xdo("key", "alt+Right")
        expect(0, 1)
        shot("expected")
        click(510, 632)
        expect(0, 2)
        click(155, 627)
        expect(7, 2)
        shot("scroll")
        xdo("key", "alt+Down")
        expect(0, 2)
        xdo("key", "alt+Right")
        expect(0, 0)
        click(450, 480)
        expect(4, 0)
        shot("wide")
        click(680, 480)
        expect(6, 0)
        click(950, 480)
        expect(7, 0)
        xdo("windowsize", window, 960 * args.scale, 680 * args.scale)
        xdo("key", "alt+Up")
        expect(6, 0)
        click(150, 579)
        expect(7, 0)
        shot("minimum")
        xdo("key", "ctrl+q")
        assert ui.wait(timeout=5) == 0
    local = directory / "quality.gui"
    original = (fixture.parent / plan["page"]).read_text()
    local.write_text(original)
    spec = directory / "plan.json"
    spec.write_text(json.dumps(plan | {"ready_node": "Title"}))
    reference = directory / "reference"

    def snapshot(name, compare=True):
        nonlocal ui, window
        folder = directory / name
        command = base + [spec, "--snapshot", folder]
        if compare:
            command += ["--baseline", reference]
        with launch(command, log, env) as ui:
            expect(0, 0)
            window = xdo(
                "search", "--onlyvisible", "--name", "^Simple Studio - Preview$"
            )
            xdo("windowfocus", window)
            shot(name)
            xdo("key", "ctrl+q")
            assert ui.wait(timeout=5) == 0
        report = json.loads((folder / "report.json").read_text())
        assert len(report["samples"]) == 8
        for i, row in enumerate(report["samples"]):
            assert (
                row["index"] == i
                and row["checks"][0]["line"] == 4
                and (folder / row["image"]).is_file()
            )
        return report["samples"]

    assert all(r["ready"] for r in snapshot("reference", False))
    assert all(
        r["comparison"] == "same" and not r["changed_pixels"]
        for r in snapshot("unchanged")
    )
    local.write_text(original.replace("FontSize: 22", "FontSize: 18"))
    for row in snapshot("changed"):
        assert (
            row["comparison"] == "changed"
            and row["changed_pixels"] > 0
            and not row["structure_changed"]
        ), row
        assert (directory / "changed" / row["diff"]).read_bytes().startswith(b"\x89PNG")
    if args.private_dpi:
        return
    local.write_text(original)
    spec.write_text(json.dumps(plan | {"ready_node": "Missing", "ready_ms": 40}))
    assert all(
        r["timeout"] and r["comparison"] == "review" and "diff" not in r
        for r in snapshot("timeout")
    )
    spec.write_text(json.dumps(plan | {"ready_node": "Title", "font_size": 18}))
    assert all(r["comparison"] == "review" for r in snapshot("mismatch"))
    assert (
        subprocess.run(
            base + [spec, "--snapshot", reference],
            capture_output=True,
            env=env,
            timeout=10,
        ).returncode
        == 1
    )
    custom = directory / "checks.json"
    plan["page"] = str(fixture.parent / plan["page"])
    plan["checks"] = [{"node": "Unknown"}, {"node": "Root"}, {"node": "Summary"}]
    custom.write_text(json.dumps(plan))
    with launch(base + [custom], log, env) as ui:
        expect(0, 0)
        for record in results():
            assert record["review"] and [c["kind"] for c in record["checks"]] == [
                "review",
                "review",
                "overflow",
            ]
        xdo(
            "windowfocus",
            xdo("search", "--onlyvisible", "--name", "^Simple Studio - Preview$"),
            "key",
            "ctrl+q",
        )
        assert ui.wait(timeout=5) == 0
    for change in (
        {"widths": [620, 320]},
        {"checks": []},
        {"sample": {"count": -3}},
        {"entry": "NoSuchPage"},
    ):
        custom.write_text(json.dumps(plan | change))
        run = subprocess.run(base + [custom], capture_output=True, env=env, timeout=8)
        assert run.returncode == 1 and run.stderr, (run, change)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        exercise(parse_args(), Path(folder))
