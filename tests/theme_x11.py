"""Verify static previews without a business module and exercise diagnostic failures."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

studio, tool, example = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory(prefix="studio-theme-") as tmp:
    root = Path(tmp)
    project = shutil.copytree(example, root / "ledger")
    (project / "ledger.py").unlink()
    env = dict(os.environ, XDG_RUNTIME_DIR=tmp, LIBSIMPLE_PLATFORM_BACKEND="x11")

    def render(name, expected):
        output = root / name
        result = subprocess.run(
            [sys.executable, "-B", tool, studio, project / "theme.json", output],
            env=env,
            timeout=60,
        )
        assert result.returncode == expected
        return json.loads((output / "summary.json").read_text())

    data = render("original", 0)
    assert data == {"samples": 32, "issues": []}, data
    for page in ("0-sample", "1-sample"):
        files = root / "original" / page
        photos = [(files / f"{i}.png").read_bytes() for i in range(8)]
        assert len(set(photos)) == 8
    for i in range(8):
        assert (root / "original" / "0-sample" / f"{i}.png").read_bytes() != (
            root / "original" / "0-empty" / f"{i}.png"
        ).read_bytes()
    theme = project / "theme.json"
    styles = json.loads(theme.read_text())
    styles["assets"] = {"logo": "missing.png"}
    theme.write_text(json.dumps(styles))
    page = project / "Main.gui"
    page.write_text(
        page.read_text().replace('ColumnSpec: "*,82"', 'ColumnSpec: "500,82"')
    )
    profile = project / "Main.preview.json"
    plan = json.loads(profile.read_text())
    plan["languages"]["en"]["heading"] = "Very long translation " * 12
    profile.write_text(json.dumps(plan))
    errors = render("invalid", 1)["issues"]
    assert any(issue.get("key") == "logo" for issue in errors), errors
    assert any(
        issue.get("kind") == "overflow" and issue["node"] == "Heading"
        for issue in errors
    ), errors
    assert any(
        issue.get("kind") == "clipped" and issue["node"] == "Delete" for issue in errors
    ), errors
