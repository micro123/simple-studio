from pathlib import Path
import sys
import tempfile
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from minimal_project import create, inspect

with tempfile.TemporaryDirectory() as path:
    root = Path(path)
    create(root)
    assert inspect(root) == []
    assert sorted(p.name for p in root.iterdir()) == [
        "Main.gui",
        "app.json",
        "model.py",
    ]
print("Three-file static project creation and inspection passed")
