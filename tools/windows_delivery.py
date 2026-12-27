"""Check trusted Windows deliveries independently of the interactive test runner."""

import argparse
import hashlib
import json
import shutil
import subprocess as sp
import zipfile
from pathlib import Path

KINDS = ("native", "lua", "python", "mixed", "books")


def sha(stream):
    return hashlib.file_digest(stream, "sha256").hexdigest()


def verify(path, kind):
    with zipfile.ZipFile(path) as z:
        meta = json.loads(z.read("release.json"))
        expected = "python" if kind == "books" else kind
        if (
            meta["kind"] != expected
            or (meta["application"] == "studio.books") != (kind == "books")
            or meta["target"] != "windows-x64"
        ):
            raise ValueError(f"Wrong application: {path}")
        files = meta["files"]
        members = [i for i in z.infolist() if not i.is_dir()]
        if (
            len(members) != len(files) + 1
            or not {"start.cmd", meta["args"][0]} <= files.keys()
        ):
            raise ValueError(f"Incomplete manifest: {path}")
        for member in members:
            if member.filename == "release.json":
                continue
            with z.open(member) as stream:
                if sha(stream) != files[member.filename]:
                    raise ValueError(f"{path}: {member.filename}")
    return meta


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("studio", type=Path)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument(
        "--samples", type=Path, help="completed release_panel_win32 output"
    )
    args = parser.parse_args()
    targets = [
        "simple-studio",
        "studio-layout-tests",
        "studio-project-tests",
        "studio-design-tests",
        "studio-toolbox-tests",
        "studio-trace-panel-tests",
    ]
    cache = (args.build / "CMakeCache.txt").read_text(encoding="utf8").splitlines()
    if any(
        line.startswith("STUDIO_LIBSIMPLE_SOURCE_DIR:PATH=") and line.split("=", 1)[1]
        for line in cache
    ):
        targets.extend(
            [
                "studio-script-examples",
                "studio-script-models",
                "studio-offscreen-models",
                "libsimple_assetpack",
            ]
        )
    sp.run(["cmake", "--build", args.build, "--target", *targets], check=True)
    sp.run(["ctest", "--test-dir", args.build, "--output-on-failure"], check=True)
    out = args.out.resolve()
    out.mkdir(parents=True)
    with args.studio.open("rb") as stream:
        if sha(stream) != args.studio.with_suffix(".zip.sha256").read_text().split()[0]:
            raise ValueError("Studio ZIP checksum")
    with zipfile.ZipFile(args.studio) as z:
        prefix = args.studio.stem + "/bin/"
        if z.testzip():
            raise ValueError("Studio ZIP damaged")
        for entry in [
            "simple-studio.exe",
            "simple-studio-preview.exe",
            "simple-app-host.exe",
            "python.exe",
            "python314.dll",
            "python314.zip",
            "LICENSE.txt",
            "simple-agent/app/ui/agent.js",
            "simple-agent.exe",
            "studio-knowledge.sqlite",
            "DLLs/_sqlite3.pyd",
            "tools/studio_agent.py",
            "studio-author.exe",
            "studio-script-editor.exe",
            "simple-assetpack.exe",
            "tools/debug_action.py",
            "tools/simple.py",
            "tools/simple.lua",
            "tools/release_panel.py",
            "tools/minimal_project.py",
            "examples/counter/host.cpp",
            "examples/agent.example.json",
            "ui/Workbench.preview.json",
            "ui/project/Project.gui",
        ]:
            z.getinfo(prefix + entry)
        sdk_dlls = {p.name: p for p in (args.sdk / "bin").glob("*.dll")}
        shared = {name for name in sdk_dlls if prefix + name in z.namelist()}
        required = {
            "native_gui.dll",
            "simple_platform.dll",
            "core.dll",
            "script.dll",
            "reflection.dll",
            "agent.dll",
            "agent_provider.dll",
            "agent_bridge.dll",
        }
        if required - shared:
            raise ValueError(f"Studio / SDK missing: {sorted(required - shared)}")
        for dll in sorted(shared):
            with (
                z.open(prefix + dll) as app,
                sdk_dlls[dll].open("rb") as sdk,
            ):
                if sha(app) != sha(sdk):
                    raise ValueError(f"Studio / SDK mismatch: {dll}")
    if not (args.sdk / "lib/cmake/libsimple/libsimpleConfig.cmake").is_file():
        raise ValueError("SDK config missing")
    shutil.copy2(args.studio, out)
    shutil.copy2(args.studio.with_suffix(".zip.sha256"), out)
    shutil.make_archive(str(out / "SDK"), "zip", args.sdk, ".")
    records = []
    for archive in out.glob("*.zip"):
        with archive.open("rb") as stream:
            records.append({"file": archive.name, "sha256": sha(stream)})
    if args.samples:
        for kind in KINDS:
            base = args.samples / kind / "build-release-windows"
            package = (
                base
                / (base / "latest.txt").read_text(encoding="utf8")
                / "application.zip"
            )
            meta = verify(package, kind)
            with package.open("rb") as stream:
                digest = sha(stream)
            (report,) = base.glob("test-*/result/status.json")
            status = json.loads(report.read_bytes())
            if (
                status["status"] != "pass"
                or status["sha256"] != digest
                or status["version"] != meta["version"]
                or len(status["runs"]) != 2
            ):
                raise ValueError(f"Regression mismatch: {report}")
            for i, run in enumerate(status["runs"], 1):
                cases = json.loads(
                    (report.parent / f"run-{i}/results/results.json").read_bytes()
                )["cases"]
                if (
                    not cases
                    or any(c["status"] != "pass" for c in cases)
                    or meta["files"][run["image"]] != run["sha256"]
                ):
                    raise ValueError(f"Failed regression: {kind} / {i}")
            name = f"{kind}-{meta['version']}.zip"
            shutil.copy2(package, out / name)
            records.append(
                {
                    "file": name,
                    "sha256": digest,
                    "kind": kind,
                    "version": meta["version"],
                }
            )
        shutil.copy2(Path(__file__).with_name("clean_windows.ps1"), out)
        # Keep the observer separate from the five application search paths.
        runner = out / "interaction.zip"
        with (
            zipfile.ZipFile(args.studio) as z,
            zipfile.ZipFile(runner, "w", zipfile.ZIP_DEFLATED) as bundle,
        ):
            for member in z.namelist():
                if not member.startswith(prefix) or member.endswith("/"):
                    continue
                name = member[len(prefix) :]
                if (
                    name.startswith(("DLLs/", "Lib/", "python3", "vcruntime", "msvcp"))
                    or name == "python.exe"
                    or name
                    in {
                        "tools/authoring.py",
                        "tools/diagnostics.py",
                        "tools/minimal_project.py",
                        "tools/studio_ci.py",
                        "tools/studio_project.py",
                        "tools/studio_release.py",
                    }
                ):
                    bundle.writestr(name, z.read(member))
            tests = Path(__file__).resolve().parents[1] / "tests"
            for name in (
                "release.json",
                "release_win32.py",
                "project_navigation_win32.py",
                "picker_win32.py",
            ):
                bundle.write(tests / name, "tests/" + name)
        with runner.open("rb") as stream:
            records.append({"file": runner.name, "sha256": sha(stream)})
    (out / "manifest.json").write_text(
        json.dumps(records, indent=2) + "\n", encoding="utf8"
    )
    print("Verified", len(records), "archives")


if __name__ == "__main__":
    main()
