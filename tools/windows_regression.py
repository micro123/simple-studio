"""Run the Windows delivery checks from an MSVC developer shell."""

import argparse
import ctypes
import json
import os
import subprocess
import sys
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--desktop", type=int, choices=(100, 150, 200))
args = parser.parse_args()
build = args.build.resolve()
out = args.output.resolve()
studio = out / "Studio"
sdk = out / "sdk"
archive = studio.with_suffix(".zip")
exe = studio / "bin/simple-studio.exe"
os.environ.update(
    STUDIO_BUILD=str(build),
    STUDIO_SDK=str(sdk / "lib/cmake/libsimple"),
    PYTHONUTF8="1",
    # New sample builds must use the same MSVC ABI as the installed SDK.
    CC="cl",
    CXX="cl",
)


def run(*command):
    print("Running", *command, flush=True)
    subprocess.run(command, check=True)


if args.desktop:
    user = ctypes.WinDLL("user32", use_last_error=True)
    if not user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4)):
        raise ctypes.WinError(ctypes.get_last_error())
    dpi = user.GetDpiForSystem()
    print("Primary desktop DPI", dpi, flush=True)
    if dpi * 100 != args.desktop * 96:
        sys.exit(f"Expected {args.desktop}% desktop, found {dpi} DPI")
    profile = Path(os.environ["MUSIC_PROFILE"])
    gui = json.loads(profile.read_bytes())["environment"]["SIMPLE_MUSIC_TEST_GUI_ROOT"]
    lab = Path(os.environ["LAB_BUILD"])

out.mkdir(parents=True)
run(
    "cmake",
    "--build",
    build,
    "--target",
    "_deps/libsimple/all",
    "simple-studio",
    "studio-script-examples",
    "studio-frame-target",
    "studio-level-preview",
    "studio-source-target",
)
run("cmake", "--install", build / "_deps/libsimple", "--prefix", sdk)
run(
    Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe",
    "-B",
    "tools/portable.py",
    build,
    studio,
    build / "modules",
)
delivery = (sys.executable, "-B", "tools/windows_delivery.py", build, archive, sdk)
run(*delivery, out / "ci")
if args.desktop:

    def test(name, *params):
        run(sys.executable, "-B", f"tests/{name}_win32.py", *params)

    # Exercise the installed workbench without sending input to the foreground.
    for name in (
        "documents",
        "dock_documents",
        "structure_commands",
        "tree_reveal",
        "grid_designer",
        "property_keys",
        "property_state",
        "named_style",
        "state_style",
        "canvas_arrange",
        "canvas_visibility",
        "component_navigation",
        "collections",
        "blank_page",
    ):
        test("isolated", f"tests/{name}_win32.py", exe, out / name)

    test(
        "installed", archive, sdk, build / "studio-frame-target.exe", out / "installed"
    )
    test("relocated", archive)
    test("recovery", exe)
    test("self_host", exe, out / "self")
    test("project_structure", exe, out / "structure")
    test("project_editing", exe)
    test("project_resources", exe, "-")
    test("project_music_preview", exe, gui, os.environ["MUSIC_PREVIEW"], out / "music")
    test("project_music", exe, profile)
    test(
        "analysis",
        exe,
        lab / "bin/libsimple_native_gui_analysis_workbench.exe",
        out / "lab",
    )
    for suite in ("source", "analysis_workbench", "runtime_ui"):
        run(
            "ctest",
            "--test-dir",
            lab,
            "--no-tests=error",
            "-R",
            f"^native_gui_{suite}$",
            "--output-on-failure",
        )
    test("release_panel", exe.parent, out / "samples")
    run(*delivery, out / "delivery", "--samples", out / "samples")
    (lua,) = (out / "delivery").glob("lua-*.zip")
    run(exe.parent / "python.exe", "-B", "tests/release_errors.py", lua)
    # Windows PowerShell 5.1 needs its own module paths when launched from pwsh.
    os.environ.pop("PSModulePath", None)
    run(
        "powershell.exe",
        "-NoProfile",
        "-ExecutionPolicy",
        "RemoteSigned",
        "-File",
        out / "delivery/clean_windows.ps1",
        "-Output",
        out / "isolated",
        "-Interaction",
    )

    # Exercise the authoring tools against the same build as the distribution.
    workbench = build / "simple-studio.exe"
    host = build / "_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
    test("documents", workbench, out / "documents-dev")
    test("console", workbench, out / "console")
    test("commands", workbench)
    test("typography", workbench)
    test("templates", workbench)
    test("snap", workbench)
    test("layouts", workbench)
    test("project_selection", workbench)
    test("property_table", workbench)
    test("resize", workbench)
    test("project_views", workbench)
    test("gesture", workbench)
    test("library", workbench)
    test("style_transfer", workbench)
    test("data", workbench)
    test("search", workbench)
    test("live", workbench)
    test("project_events", workbench, host)
    test("project_theme", workbench)
    test("project_components", workbench, host)
    if any(
        os.environ.get(k) for k in ("STUDIO_CLANGD", "STUDIO_PYRIGHT", "STUDIO_LUA_LS")
    ):
        test(
            "language_server",
            build,
            Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe",
        )
    test("replace", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
    test("ledger", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
    test("mixed", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
    test("hot", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
    test("schema", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
    test("debug", build, Path(os.environ["STUDIO_PYTHON_HOME"]) / "python.exe")
