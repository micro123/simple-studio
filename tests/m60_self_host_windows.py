"""Edit and rebuild a disposable copy of Studio through its current native editor."""

import argparse
import os
import shutil
import subprocess
from pathlib import Path

from edit_run_automation import capture, connect, write_text
from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("output", type=Path)
    args, cmake_options = parser.parse_known_args()
    build, sdk, output = args.build.resolve(), args.sdk.resolve(), args.output.resolve()
    repo = Path(__file__).resolve().parents[1]
    source = output / "studio"
    source.mkdir(parents=True)
    for name in (
        "cmake",
        "src",
        "preview_host",
        "ui",
        "tools",
        "templates",
        "examples",
        "docs",
        "tests",
    ):
        shutil.copytree(
            repo / name, source / name, ignore=shutil.ignore_patterns("__pycache__")
        )
    for name in ("CMakeLists.txt", "README.md"):
        shutil.copy2(repo / name, source)
    page = source / "ui/Workbench.gui"
    original = page.read_text(encoding="utf-8")
    changed = original.replace("#1c2029", "#174347", 1)
    assert changed != original
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    peer = build / "simple-native-devtools.exe"
    if not peer.is_file():
        peer = (
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe"
        )

    def session(folder, edit):
        with (output / ("edit.log" if edit else "rebuilt.log")).open("wb") as log:
            process = subprocess.Popen(
                [
                    folder / "simple-studio.exe",
                    "--project",
                    page.parent,
                    "--entry",
                    page.name,
                    "--automation",
                    "m60-self",
                ],
                env=env,
                stdout=log,
                stderr=log,
            )
            client = None
            try:
                client = connect("m60-self", peer, process)
                (window,) = client.windows()
                if edit:
                    window.find_one(automation_id="CodeView").invoke()
                    editor = window.locator(automation_id="source:Workbench.gui").wait(
                        "visible"
                    )
                    write_text(window, editor, changed)
                    window.until(lambda _: editor.describe()["value"] == changed)
                    window.find_one(automation_id="Undo").invoke()
                    window.until(lambda _: editor.describe()["value"] == original)
                    window.find_one(automation_id="Redo").invoke()
                    window.until(lambda _: editor.describe()["value"] == changed)
                    window.find_one(automation_id="Save").invoke()
                    window.until(lambda _: page.read_text(encoding="utf-8") == changed)
                    capture(window, output, "self-edit-saved")
                else:
                    window.until(
                        lambda s: any(
                            n["automation_id"] == "PreviewStatus"
                            and "已显示" in n["name"]
                            for n in s["nodes"]
                        ),
                        timeout=45,
                    )
                    capture(window, output, "rebuilt-self-preview")
                    image = Image.open(output / "rebuilt-self-preview.png").convert(
                        "RGB"
                    )
                    assert (
                        sum(
                            count
                            for count, color in image.getcolors(
                                image.width * image.height
                            )
                            if color == (23, 67, 71)
                        )
                        > 2000
                    )
            finally:
                if client:
                    client.close()
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=10)

    session(build, True)
    dest = output / "build"
    with (output / "configure.log").open("wb") as log:
        subprocess.run(
            [
                "cmake",
                "-S",
                source,
                "-B",
                dest,
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DBUILD_TESTING=OFF",
                "-DSTUDIO_LIBSIMPLE_SOURCE_DIR=",
                "-Dlibsimple_DIR=" + str(sdk),
                *cmake_options,
            ],
            check=True,
            stdout=log,
            stderr=log,
        )
    with (output / "build.log").open("wb") as log:
        subprocess.run(
            ["cmake", "--build", dest, "--target", "simple-studio", "-j", "4"],
            check=True,
            stdout=log,
            stderr=log,
        )
    assert (dest / "ui/Workbench.gui").read_text(encoding="utf-8") == changed
    session(dest, False)
    assert (repo / "ui/Workbench.gui").read_text(encoding="utf-8") == original
    print(
        "Studio self edit, whole undo/redo, save, installed-SDK rebuild and new preview passed",
        flush=True,
    )


if __name__ == "__main__":
    main()
