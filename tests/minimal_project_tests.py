"""Exercise real templates, source navigation, and inert preview generation."""

from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import studio_project as projects
from authoring import Plan

with tempfile.TemporaryDirectory() as path:
    for kind, entry in (("python", "model.py"), ("lua", "model.lua")):
        root = Path(path) / kind
        projects.change(Plan(root), "new", [kind, "blank"]).apply()
        assert sorted(p.name for p in root.iterdir()) == ["Main.gui", "app.json", entry]
        plan = projects.change(Plan(root), "event", ["Another", "refresh"])
        name, offset = plan.jump
        assert name == entry and plan.after[name][offset:].startswith(
            ("pass", "-- TODO")
        )
        undo = plan.apply()
        assert len(list(root.iterdir())) == 3
        script = root / entry
        original = script.read_bytes()
        script.write_bytes(
            (
                b"raise RuntimeError()\n"
                if kind == "python"
                else b'error("unexpected")\n'
            )
            + original
        )
        profile = projects.preview(Plan(root))
        assert profile["bindings"]["commands"] == {"increment": [], "refresh": []}
        assert profile["resources"] == {"script.count": 0, "script.phase": "Starting"}

        def design(args, directory):
            import json

            assert json.loads((directory / "Main.preview.json").read_bytes()) == profile
            return 0

        projects.run_child = design
        projects.STATE = Path(path) / "state"
        assert projects.launch(Plan(root), "preview") == 0
        assert not (root / "Main.preview.json").exists()
        script.write_bytes(original)
        undo.apply()
        assert "refresh" not in projects.preview(Plan(root))["bindings"]["commands"]
