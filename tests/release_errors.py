"""Check failure attribution using an existing trusted Studio Lua release."""

import argparse
import json
import os
import shutil
import subprocess as sp
import sys
import tempfile
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("archive", type=Path)
args = parser.parse_args()
with tempfile.TemporaryDirectory(dir=args.archive.resolve().parent) as tmp:
    work = Path(tmp)
    with zipfile.ZipFile(args.archive) as z:
        meta = json.loads(z.read("release.json"))
        assert meta["kind"] == "lua"
        z.extractall(work / "content")

    def expect(case, stage, *arguments):
        out = work / case
        result = sp.run(
            [
                sys.executable,
                "-B",
                root / "tools/studio_release.py",
                *arguments,
                "--out",
                out,
            ],
            capture_output=True,
            check=False,
        )
        report = json.loads((out / "status.json").read_bytes())
        assert (
            result.returncode == 1
            and report["stage"] == stage
            and report["status"] == "error"
        ), (case, report)
        print(case, stage)
        return report

    version = ["--version", meta["version"]]
    expect("missing", "transfer", "deploy", work / "absent.zip", *version)
    expect(
        "wrong-version",
        "version",
        "deploy",
        args.archive,
        "--version",
        "bad-" + meta["version"],
    )
    (work / "content/application.assets").write_bytes(b"invalid")
    damaged = shutil.make_archive(str(work / "damaged"), "zip", work / "content")
    expect("damaged", "version", "deploy", damaged, *version)

    # Valid manifest with an invalid launch option exercises process startup errors.
    with zipfile.ZipFile(args.archive) as z:
        z.extract("application.assets", work / "content")
    meta["args"].append("--invalid-option")
    (work / "content/release.json").write_text(json.dumps(meta))
    broken = shutil.make_archive(str(work / "broken"), "zip", work / "content")
    expect("startup", "start", "deploy", broken, *version)
    plan = work / "fail.json"
    case = {
        "id": "intentional",
        "stage": "interaction",
        "command": ["{python}", "-c", "raise SystemExit(3)"],
    }
    plan.write_text(json.dumps({"projects": {"demo": {"main": [case]}}}))
    expect("case", "regression", "deploy", args.archive, *version, "--plan", plan)
    profile = work / "profile.json"
    profile.write_text(json.dumps({"target": "windows-x64", "version": "1.0.0"}))
    project = shutil.copytree(root / "examples/books", work / "books")
    sys.path.insert(0, str(root / "tools"))
    from studio_release import collect

    try:
        collect(work, [Path(os.environ["SystemRoot"]) / "SysWOW64/kernel32.dll"], [])
    except ValueError as error:
        assert "x64" in str(error)
        print("wrong-architecture build")
    else:
        raise AssertionError("接受了 Win32 DLL")
    options = json.loads((root / "examples/windows-x64.json").read_bytes())
    options["imports"] = ["studio_missing_package"]
    profile.write_text(json.dumps(options))
    failed = expect("missing-import", "build", "pack", project, profile)
    assert "No module named 'studio_missing_package'" in failed["message"], failed
    del options["imports"]
    profile.write_text(json.dumps(options))
    rules = project / "rules.py"
    with rules.open("a", encoding="utf8") as stream:
        stream.write("\nimport studio_missing_rule_dependency\n")
    failed = expect("rule-import", "build", "pack", project, profile)
    assert "No module named 'studio_missing_rule_dependency'" in failed["message"], (
        failed
    )
    manifest = project / "assets.json"
    assets = json.loads(manifest.read_bytes())
    assets["files"] = [f for f in assets["files"] if f["path"] != "rules.py"]
    manifest.write_text(json.dumps(assets))
    failed = expect("missing-rule", "build", "pack", project, profile)
    assert "资源清单缺少 rules.py" in failed["message"], failed
    shutil.copyfile(root / "examples/books/assets.json", manifest)
    shutil.copyfile(root / "examples/books/rules.py", rules)
    (project / "Edit.gui").unlink()
    expect("missing-page", "build", "pack", project, profile)
