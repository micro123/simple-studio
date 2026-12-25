from pathlib import Path
import tempfile
from tools.minimal_project import create, inspect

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
