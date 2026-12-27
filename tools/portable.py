"""Assemble a Windows Studio development distribution from a Release build."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument(
    "modules",
    type=Path,
    help="pefile, Pillow, markdown-it-py and pywin32 installed with --target",
)
parser.add_argument(
    "--embed",
    type=Path,
    default=os.environ.get("STUDIO_PYTHON_EMBED"),
    help="Official CPython x64 Windows embeddable archive",
)
args = parser.parse_args()
if sys.platform != "win32" or sys.version_info[:2] != (3, 14) or sys.maxsize <= 2**32:
    parser.error("Use Windows CPython 3.14 x64 matching the script plugin")
embed = args.embed or args.build / "python-3.14.10-embed-amd64.zip"
if not embed.is_file():
    parser.error(
        "Set STUDIO_PYTHON_EMBED to the CPython 3.14.10 x64 embeddable archive"
    )
with embed.open("rb") as stream:
    if (
        hashlib.file_digest(stream, "sha256").hexdigest()
        != "90905e64a840557d8c1bc4f5b74db3d7ee85e3ffb217611cac1c7813acea4159"
    ):
        parser.error("CPython 3.14.10 x64 embedded archive SHA-256 mismatch")
out = args.output.resolve()
out.mkdir(parents=True)
subprocess.run(["cmake", "--install", args.build, "--prefix", out], check=True)
bin_dir = out / "bin"
deps = args.build / "_deps/libsimple"
host = deps / "tools/simple-app-host"
crt = next((Path(os.environ["VCToolsRedistDir"]) / "x64").glob("Microsoft.VC*.CRT"))
for file in crt.glob("*.dll"):
    shutil.copy2(file, bin_dir)
if (bin_dir / "simple-app-host.exe").exists():
    # Installed SDK tools and licenses are staged by the install rules.
    host = args.build
else:
    for file in [
        host / "simple-app-host.exe",
        deps / "tools/simple-native-devtools/simple-native-devtools.exe",
        *host.glob("*.lsplugin"),
        deps / "tools/simple-assetpack/simple-assetpack.exe",
    ]:
        shutil.copy2(file, bin_dir)
    shutil.copytree(deps / "licenses", out / "share/simple-studio/licenses")
for dll in host.glob("*.dll"):
    if not (bin_dir / dll.name).exists():
        shutil.copy2(dll, bin_dir)
# Use the standard Windows home layout for both the CLI and the script host.
with zipfile.ZipFile(embed) as runtime:
    for name in runtime.namelist():
        if name in (
            "python.exe",
            "python3.dll",
            "python314.dll",
            "python314.zip",
            "LICENSE.txt",
        ):
            runtime.extract(name, bin_dir)
        elif name.endswith((".dll", ".pyd")) and not name.startswith("vcruntime"):
            runtime.extract(name, bin_dir / "DLLs")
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
        "import ssl, sqlite3, win32gui, pefile, PIL.Image, markdown_it, encodings; assert 'python314.zip' in encodings.__file__",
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
