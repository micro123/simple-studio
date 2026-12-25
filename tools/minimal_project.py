"""Create and inspect the three-file script project form without running it."""

import json
from pathlib import Path


def create(root, language="python", title="Simple App"):
    root = Path(root)
    root.mkdir(parents=True, exist_ok=True)
    entry = "model.py" if language == "python" else "model.lua"
    (root / "app.json").write_text(
        json.dumps(
            {
                "id": "studio.app",
                "title": title,
                "page": "Main.gui",
                "script": entry,
                "width": 480,
                "height": 340,
            },
            indent=2,
        )
        + "\n",
        encoding="utf8",
    )
    (root / "Main.gui").write_text(
        'component Main { Panel { TextBlock { Text: "Hello"; } } }\n', encoding="utf8"
    )
    (root / entry).write_text(
        "# model\n" if language == "python" else "-- model\n", encoding="utf8"
    )


def inspect(root):
    root = Path(root)
    config = json.loads((root / "app.json").read_text(encoding="utf8"))
    required = {"app.json", "Main.gui", config["script"]}
    return sorted(name for name in required if not (root / name).is_file())
