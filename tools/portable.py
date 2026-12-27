"""Assemble a Windows Studio development distribution from a Release build."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import os

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument(
    "modules",
    type=Path,
    help="pefile, Pillow, markdown-it-py and pywin32 installed with --target",
)
args = parser.parse_args()
out = args.output.resolve()
out.mkdir(parents=True)
subprocess.run(["cmake", "--install", args.build, "--prefix", out], check=True)
bin_dir = out / "bin"
deps = args.build / "_deps/libsimple"
host = deps / "tools/simple-app-host"
home = Path(sys.base_prefix)
crt = next((Path(os.environ["VCToolsRedistDir"]) / "x64").glob("Microsoft.VC*.CRT"))
for file in [
    host / "simple-app-host.exe",
    deps / "tools/simple-native-devtools/simple-native-devtools.exe",
    *host.glob("*.lsplugin"),
    *(dll for dll in host.glob("*.dll") if not (bin_dir / dll.name).exists()),
    deps / "tools/simple-assetpack/simple-assetpack.exe",
    *crt.glob("*.dll"),
    home / "python.exe",
    *home.glob("python3*.dll"),
    home / "LICENSE.txt",
]:
    shutil.copy2(file, bin_dir)
shutil.copytree(deps / "licenses", out / "share/simple-studio/licenses")
for part in ["Lib", "DLLs"]:
    shutil.copytree(
        home / part,
        bin_dir / part,
        ignore=shutil.ignore_patterns(
            "site-packages",
            "__pycache__",
            "test",
            "tests",
            "tkinter",
            "idlelib",
            "_test*",
            "_tkinter*",
            "tk*.dll",
            "tcl*.dll",
            "*.pdb",
        ),
    )
shutil.copytree(
    args.modules,
    bin_dir / "Lib/site-packages",
    ignore=shutil.ignore_patterns("__pycache__", ".lock"),
)
subprocess.run(
    [
        bin_dir / "python.exe",
        "-I",
        "-B",
        "-c",
        "import win32gui, pefile, PIL.Image, markdown_it",
    ],
    check=True,
)
for lang in ("lua", "python"):
    if len(list(bin_dir.glob(f"libsimple.script.{lang}-*.lsplugin"))) != 1:
        raise SystemExit("Missing or ambiguous plugin: " + lang)
archive = Path(shutil.make_archive(str(out), "zip", out.parent, out.name))
with archive.open("rb") as stream:
    archive.with_suffix(".zip.sha256").write_text(
        hashlib.file_digest(stream, "sha256").hexdigest() + "  " + archive.name + "\n",
        encoding="utf8",
    )
