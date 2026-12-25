"""Validate a locally produced Studio ZIP in a fresh directory on Windows."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile


def verify(package, sdk, fixture, output):
    tests = Path(__file__).resolve().parent
    expected = Path(str(package) + ".sha256").read_text().split()[0]
    assert hashlib.sha256(package.read_bytes()).hexdigest() == expected
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output, prefix="独立 安装 ") as tmp:
        root = Path(tmp)
        with ZipFile(package) as archive:
            archive.extractall(root)
        binary = root / package.stem / "bin"
        studio = binary / "simple-studio.exe"
        integration = binary.parent / "share/simple-studio"
        check = integration / "cmake/InstallRuntime.cmake"
        programs = {"simple-studio.exe", "simple-studio-preview.exe", "simple-i18n.exe"}
        if (binary / "tools/studio_project.py").exists():
            programs.update(
                {
                    "python.exe",
                    "studio-author.exe",
                    "studio-script-editor.exe",
                    "simple-app-host.exe",
                    "simple-assetpack.exe",
                }
            )
        assert {x.name for x in binary.glob("*.exe")} == programs
        for group in ("runtime", "crypto", "host-tools"):
            assert (
                binary.parent / "share/simple-studio/licenses" / group / "NOTICE.txt"
            ).is_file()

        def audit(directory):
            return subprocess.run(
                [
                    "cmake",
                    f"-Dstudio_bin={directory.as_posix()}",
                    "-Dstudio_i18n=1",
                    "-P",
                    check,
                ],
                capture_output=True,
                timeout=45,
            )

        verified = audit(binary)
        assert verified.returncode == 0, verified.stderr
        damaged = root / "incomplete"
        shutil.copytree(
            binary, damaged, ignore=shutil.ignore_patterns("native_gui.dll")
        )
        missing = audit(damaged)
        assert (
            missing.returncode != 0 and b"native_gui.dll" in missing.stderr.lower()
        ), missing.stderr

        clean = root / "empty"
        clean.mkdir()
        env = os.environ.copy()
        windows = Path(os.environ["SystemRoot"])
        env["PATH"] = os.pathsep.join(map(str, [windows / "System32", windows]))
        env.pop("STUDIO_I18N", None)

        def run(*args, timeout=100):
            subprocess.run(args, cwd=clean, env=env, check=True, timeout=timeout)

        assert b"--snapshot-only" in subprocess.check_output(
            [studio, "--help"], env=env, cwd=clean, timeout=10
        )
        print(
            "ZIP hash, runtime closure, missing DLL and clean launch passed", flush=True
        )
        # Configure only. Studio must perform the first compile and deployment.
        source = root / "consumer"
        build = root / "build"
        source.mkdir()
        for file in (
            tests / "source_target.cpp",
            tests / "fixture.hpp",
            tests / "fixtures/installed/CMakeLists.txt",
            tests.parent / "examples/run-project/monitor.py.in",
        ):
            shutil.copy(file, source)
        subprocess.run(
            [
                "cmake",
                "-S",
                source,
                "-B",
                build,
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_CXX_COMPILER=cl",
                f"-Dlibsimple_DIR={sdk.as_posix()}/lib/cmake/libsimple",
                f"-DSTUDIO_DIR={integration.as_posix()}",
            ],
            check=True,
            timeout=60,
            cwd=clean,
        )
        candidate = build / "studio-source-target-Release.studio.json"
        assert candidate.is_file() and not (build / "studio-source-target.exe").exists()
        for name, extra in [
            ("workspace", [candidate]),
            ("editing", []),
            ("design", []),
            ("properties", [binary / "simple-i18n.exe"]),
            ("resources", ["-", output]),
        ]:
            run(
                sys.executable, "-B", tests / f"project_{name}_win32.py", studio, *extra
            )
        run(
            sys.executable,
            "-B",
            tests / "frame_win32.py",
            studio,
            fixture,
            output / "frames",
        )
        # The external candidate still builds with its own compiler and CMake.
        subprocess.run(
            [
                sys.executable,
                "-B",
                tests / "project_results_win32.py",
                studio,
                candidate,
                output,
            ],
            cwd=clean,
            check=True,
            timeout=150,
        )
        assert (build / "studio-source-target.exe").is_file()
        assert (build / "native_gui.dll").read_bytes() == (
            sdk / "bin/native_gui.dll"
        ).read_bytes()
        assert not list(clean.iterdir()), list(clean.iterdir())


if __name__ == "__main__":
    verify(*(Path(arg).resolve() for arg in sys.argv[1:]))
    print("Studio package acceptance passed")
