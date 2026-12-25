"""Check the generated project without executing business scripts."""

from pathlib import Path
import json

root = Path(__file__).resolve().parent.parent
app = json.loads((root / "app.json").read_text())
files = {
    row["path"]: row["source"]
    for row in json.loads((root / "assets.json").read_text())["files"]
}
for entry in app["windows"]:
    assert (root / files[entry["page"]]).is_file()
if "script" in app:
    assert (root / files[app["script"]["entry"]]).is_file()
