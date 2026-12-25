"""Prove independent CI failure classes, immutable approval, recovery and mixed profiling."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from authoring import BUILD, ROOT, dump
from diagnostics import Diagnostics
from studio_project import HOST

ci = [sys.executable, "-B", ROOT / "tools/studio_ci.py"]


def call(*args, code=0):
    result = sp.run([*ci, *args], timeout=115)
    assert result.returncode == code, (args, result.returncode)


def digest(root):
    return {
        p.relative_to(root): hashlib.sha256(p.read_bytes()).hexdigest()
        for p in root.rglob("*")
        if p.is_file()
    }


def check_ci(tmp):
    first = tmp / "capture"
    call("run", ROOT / "examples/regression.json", "--out", first)
    cases = json.loads((first / "results.json").read_text())["cases"]
    assert len(cases) == 11 and sum(len(r["samples"]) for r in cases) == 16
    assert (first / "books/edit/save-jump/exception.png").is_file()
    versions = tmp / "versions"
    version = ["--versions", versions, "--version", "review-1"]
    call("approve", "--out", first, *version)
    original = digest(versions)
    call("approve", "--out", first, *version, code=2)
    ledger = shutil.copytree(ROOT / "examples/ledger", tmp / "ledger")
    plan = tmp / "test.json"
    projects = json.loads((ROOT / "examples/regression.json").read_text())["projects"]
    check = dict(
        id="total",
        stage="model",
        source="check.py:1",
        command=["{python}", "-B", "check.py"],
    )
    projects["ledger"]["main"].append(check)
    plan.write_text(dump({"projects": {"ledger": projects["ledger"]}}))
    page = ledger / "Main.gui"
    text = page.read_text()
    page.write_text(text.replace("FontSize: 23", "FontSize: 17"))
    assertion = tmp / "check.py"
    assertion.write_text("assert 1 + 1 == 3, 'wrong total'\n")
    targets = ["--target", "ledger/main", "--target", "ledger/edit"]
    broken = tmp / "broken"
    call("run", plan, *version, *targets, "--out", broken, code=1)
    errors = ET.parse(broken / "junit.xml").findall(".//failure")
    assert {err.get("type") for err in errors} == {"model", "visual"}
    assert "wrong total" in (broken / "ledger/main/total/case.log").read_text()
    results = json.loads((broken / "results.json").read_text())["cases"]
    assert all(
        s["pixels"]
        and "Main.gui:5" in s["locations"]
        and (broken / results[0]["id"] / "previous" / s["previous"]).is_file()
        and (broken / results[0]["id"] / "snapshot" / s["diff"]).is_file()
        for s in results[0]["samples"]
    )
    assert results[-1]["status"] == "pass"
    call(
        "approve",
        "--out",
        broken,
        "--versions",
        versions,
        "--version",
        "broken",
        code=2,
    )
    page.write_text(text)
    assertion.write_text("assert 1 + 1 == 2\n")
    call("run", plan, *version, *targets, "--out", tmp / "fixed")
    assert original == digest(versions)


def check_startup(tmp):
    project = shutil.copytree(ROOT / "examples/books", tmp / "binding")
    page = project / "Main.gui"
    page.write_text(
        page.read_text().replace('resource("script.paper")', 'resource("missing")')
    )
    result = sp.run(
        [
            HOST,
            project,
            "--renderer",
            "software",
            "--backend",
            "x11",
            "--diagnostics",
            "--frames",
            "1",
        ],
        env=dict(os.environ, XDG_DATA_HOME=str(tmp)),
        capture_output=True,
        timeout=15,
    )
    trace = Diagnostics(project)
    trace.feed(result.stdout + result.stderr, True)
    assert (
        result.returncode
        and "绑定错误" in trace.render(result.returncode)
        and "binding" in trace.positions
    ), result
    result = sp.run(
        [HOST, tmp / "missing", "--diagnostics", "--frames", "1"],
        capture_output=True,
        timeout=15,
    )
    trace = Diagnostics(project)
    trace.feed(result.stdout + result.stderr, True)
    assert (
        result.returncode
        and "宿主启动失败" in trace.render(result.returncode)
        and not trace.positions
    )


with tempfile.TemporaryDirectory(prefix="studio-regression-") as temp:
    root = Path(temp)
    check_startup(root)
    check_ci(root)
    sp.run(
        [
            sys.executable,
            "-B",
            ROOT / "tools/studio_profile.py",
            "benchmark",
            "--out",
            root / "bench",
        ],
        check=True,
        timeout=100,
    )
    result = json.loads((root / "bench/performance.json").read_text())
    assert (
        result["mixed"]["script_calls"] == 40 and result["native"]["script_calls"] == 0
    )
    assert [r["stage"] for r in result["faults"]] == ["build", "load", "service"]
