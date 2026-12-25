"""Launch one trusted example from a temporary application directory."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("example", choices=("lua", "python", "mixed", "ledger"))
    parser.add_argument("--plugin", type=Path)
    parser.add_argument("--theme", choices=("light", "dark"), default="dark")
    parser.add_argument("--language", choices=("en", "zh-CN"), default="en")
    parser.add_argument("--page", choices=("Main", "Edit"), default="Main")
    parser.add_argument("--frames", type=int)
    args = parser.parse_args()
    ledger = args.example == "ledger"
    source = (
        Path(__file__).resolve().parents[1]
        / "examples"
        / ("ledger" if ledger else "counter")
    )
    with tempfile.TemporaryDirectory(prefix="studio-example-") as tmp:
        project = shutil.copytree(source, Path(tmp) / "application")
        manifest = project / "app.json"
        app = json.loads(manifest.read_text())
        if ledger:
            profile = json.loads((project / f"{args.page}.preview.json").read_text())
            palette = json.loads((project / "theme.json").read_text())
            app["resources"] = dict(palette[args.theme])
            app["resources"].update(
                {
                    k: v
                    for k, v in profile["languages"][args.language].items()
                    if not k.startswith("script.")
                }
            )
            app["windows"][0].update(page=args.page + ".gui", height=profile["height"])
        elif args.example == "python":
            app["script"]["entry"] = "counter.py"
        elif args.example == "mixed":
            if not args.plugin:
                parser.error("mixed requires --plugin")
            shutil.copy(args.plugin, project)
            app["module"] = {"file": args.plugin.name}
            app["script"] = {"entry": "mixed.lua", "services": ["counter.math"]}
            assets = project / "assets.json"
            data = json.loads(assets.read_text())
            for file in ("mixed.lua", args.plugin.name):
                data["files"].append({"path": file, "source": file})
            assets.write_text(json.dumps(data))
        manifest.write_text(json.dumps(app))
        command = [
            args.host.resolve(),
            project,
            "--backend",
            "x11",
            "--renderer",
            "software",
        ]
        if args.frames:
            command.extend(["--frames", str(args.frames)])
        return subprocess.run(command).returncode


if __name__ == "__main__":
    raise SystemExit(main())
