"""Create, edit, debug, package and deploy applications with source or installed tools."""

import argparse
import json
import os
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tools", type=Path)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--sdk", default="source")
    parser.add_argument("--deploy", action="store_true")
    args = parser.parse_args()
    tools, build, output = (
        args.tools.resolve(),
        args.build.resolve(),
        args.output.resolve(),
    )
    output.mkdir(parents=True, exist_ok=True)
    installed = (tools.parent / "python.exe").is_file()
    python = tools.parent / "python.exe" if installed else Path(os.sys.executable)
    env = dict(
        os.environ,
        STUDIO_BUILD=str(build),
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
        PYTHONUTF8="1",
        CC="cl",
        CXX="cl",
    )
    env.pop("PYTHONHOME", None)
    env.pop("PYTHONPATH", None)
    if not installed:
        env["PYTHONPATH"] = str(build / "modules")

    def run(label, script, *params, input=None):
        result = subprocess.run(
            [python, "-X", "utf8", "-B", tools / script, *map(str, params)],
            env=env,
            input=input,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=300,
            check=False,
        )
        (output / (label + ".log")).write_bytes(result.stdout)
        assert result.returncode == 0, result.stdout.decode(errors="replace")[-6000:]
        return result.stdout

    for kind in ("python", "native"):
        root = output / kind
        packed = output / (kind + "-package")
        if args.deploy:
            params = []
            if kind == "python":
                params = [
                    "--plan",
                    Path(__file__).with_name("release.json"),
                    "--observe",
                    "count,phase",
                ]
            run(
                kind + "-deploy",
                "studio_release.py",
                "deploy",
                packed / "application.zip",
                "--version",
                "1.0.0",
                "--restart",
                *params,
                "--out",
                output / (kind + "-deployed"),
            )
            status = json.loads(
                (output / (kind + "-deployed/status.json")).read_bytes()
            )
            assert status["status"] == "pass" and len(status["runs"]) == 2
            print(kind, "standalone package and restart passed", flush=True)
            continue
        run(
            kind + "-new",
            "studio_project.py",
            "new",
            root,
            kind,
            "blank" if kind == "python" else "dashboard",
            "--apply",
        )
        run(
            kind + "-sdk",
            "studio_project.py",
            "select",
            root,
            "sdk",
            args.sdk,
            "--apply",
        )
        run(
            kind + "-design",
            "studio_project.py",
            "replace",
            root,
            "New application" if kind == "python" else "Dashboard",
            "Delivery application",
            "--apply",
        )
        if kind == "python":
            run(
                "model",
                "studio_project.py",
                "model",
                root,
                "string",
                "delivery",
                "Local fixture",
                "--apply",
            )
            run(
                "binding",
                "studio_project.py",
                "event",
                root,
                "Another",
                "accepted",
                "--apply",
            )
            text = (root / "Main.gui").read_text(encoding="utf-8")
            assert "script.accepted()" in text and "Text: script.count" in text
            assert "def accepted" in (root / "model.py").read_text(encoding="utf-8")
            source = (root / "model.py").read_text(encoding="utf-8")
            line = source[: source.index("self.count += 1")].count("\n") + 1
            debug = run(
                "debug",
                "debug_action.py",
                root,
                "increment",
                line,
                "[]",
                "self.count",
                input=b"step\ncontinue\n",
            )
            assert b"STUDIO_DEBUG" in debug and b"self.count" in debug
        run(kind + "-check", "studio_project.py", "check", root)
        if kind == "native":
            run("native-build", "studio_project.py", "build", root)
            assert (root / "build-Release/application.exe").is_file()
        profile = root / "windows-x64.json"
        profile.write_text(
            json.dumps(
                {
                    "target": "windows-x64",
                    "version": "1.0.0",
                    "python": str(python.parent),
                }
            ),
            encoding="utf-8",
        )
        run(kind + "-pack", "studio_release.py", "pack", root, profile, "--out", packed)
        assert json.loads((packed / "status.json").read_bytes())["status"] == "pass"
        print(kind, "empty project, edits, check and package passed", flush=True)


if __name__ == "__main__":
    main()
