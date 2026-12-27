"""Build, deploy and exercise trusted Studio projects on Windows x64."""

import argparse
import ast
import hashlib
import json
import os
import re
import shutil
import subprocess as sp
import sys
import tempfile
import time
import uuid
import zipfile
from pathlib import Path

from authoring import BUILD, INSTALLED, Plan, dump, local
from studio_ci import name
from studio_project import MODULE, assets as project_assets, build, check, load

PACK = (
    BUILD / "simple-assetpack.exe"
    if INSTALLED
    else BUILD / "_deps/libsimple/tools/simple-assetpack/simple-assetpack.exe"
)
SYSTEM = Path(os.environ["SystemRoot"]) / "System32"


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def collect(folder, roots, search):
    import pefile

    pending = list(roots)
    seen = set()
    while pending:
        source = pending.pop()
        if source in seen:
            continue
        seen.add(source)
        try:
            pe = pefile.PE(str(source), fast_load=True)
        except pefile.PEFormatError as exc:
            raise ValueError(f"无效 PE 文件 {source}") from exc
        with pe:
            if pe.FILE_HEADER.Machine != 0x8664:
                raise ValueError(f"需要 x64 文件 {source}")
            pe.parse_data_directories(directories=[1])
            for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
                dll = entry.dll.decode("ascii").lower()
                if dll.startswith(("api-ms-", "ext-ms-")):
                    continue
                found = next(
                    (d / dll for d in [source.parent, *search] if (d / dll).is_file()),
                    None,
                )
                if not found:
                    if (SYSTEM / dll).is_file() and not dll.startswith(
                        ("msvcp14", "vcruntime14", "concrt14")
                    ):
                        continue
                    raise ValueError(f"{source.name} 缺少 {dll}")
                target = folder / dll
                if target.exists():
                    if not found.samefile(target) and digest(found) != digest(target):
                        raise ValueError("依赖版本冲突 " + dll)
                else:
                    shutil.copyfile(found, target)
                pending.append(target)


def python_imports(stage, entry):
    """Follow packaged relative imports without executing application code."""
    pending = {local(stage, entry)}
    seen = set()
    imports = set()
    while pending:
        source = pending.pop()
        seen.add(source)
        for node in ast.walk(
            ast.parse(source.read_bytes(), str(source.relative_to(stage)))
        ):
            if isinstance(node, ast.Import):
                imports.update(alias.name for alias in node.names)
            elif isinstance(node, ast.ImportFrom):
                if not node.level:
                    imports.add(node.module)
                    continue
                base = source.parent
                for _ in range(node.level - 1):
                    if base == stage:
                        raise ValueError(f"{source.name} 的相对导入超出项目")
                    base = base.parent
                names = [node.module] if node.module else [a.name for a in node.names]
                for name in names:
                    module = base.joinpath(*name.split("."))
                    candidates = (
                        module.with_suffix(".py"),
                        module / "__init__.py",
                        module.with_suffix(".pyd"),
                    )
                    target = next((p for p in candidates if p.is_file()), None)
                    if target is None:
                        raise ValueError(
                            f"{source.name} 的资源清单缺少模块 {module.relative_to(stage)}"
                        )
                    if target.suffix == ".py" and target not in seen:
                        pending.add(target)
    # The embedded script host supplies this module.
    return imports - {"simple"}


def package(root, profile, folder):
    plan = Plan(root)
    cfg = load(plan)
    if profile["target"] != "windows-x64" or cfg["configuration"] != "Release":
        raise ValueError("仅支持 windows-x64 Release")
    if profile.get("data", "shared") not in ("fresh", "shared") or profile.get(
        "logs", "full"
    ) not in ("summary", "full"):
        raise ValueError("无效的数据或日志策略")
    version = name(profile["version"])
    host = check(plan, cfg)
    binary = build(root, cfg)
    app = json.loads(plan.read("app.json"))
    files = project_assets(plan)["files"]
    if len(app["windows"]) == 1:
        app["windows"][0]["page"] = cfg["page"]
    kind = cfg["kind"]
    if kind != "native":
        script = app["script"]["entry"]
    roots = []
    search = [folder, host.parent, BUILD]
    search.extend(
        Path(os.path.expandvars(d)).resolve() for d in profile.get("runtime", [])
    )
    if "VCToolsRedistDir" in os.environ:
        search.extend(
            (Path(os.environ["VCToolsRedistDir"]) / "x64").glob("Microsoft.VC*.CRT")
        )
    licenses = (
        BUILD.parent / "share/simple-studio/licenses"
        if INSTALLED
        else BUILD / "_deps/libsimple/licenses"
    )
    shutil.copytree(licenses / "runtime", folder / "licenses/runtime")
    if binary:
        roots.append(binary)
        search.insert(1, binary.parent)
    exe = binary if kind == "native" else host
    shutil.copyfile(exe, folder / exe.name)
    args = [exe.name]
    env = []
    if kind == "native":
        args.append(cfg["page"])
    else:
        roots.append(host)
        args += ["application.assets", "--renderer", "software"]
        language = "python" if script.endswith(".py") else "lua"
        if language == "lua":
            shutil.copytree(licenses / "script", folder / "licenses/script")
        candidates = list(host.parent.glob(f"libsimple.script.{language}-*.lsplugin"))
        if len(candidates) != 1:
            raise ValueError(f"需要唯一的 {language} 插件，找到 {len(candidates)} 个")
        plugin = candidates[0]
        shutil.copyfile(plugin, folder / plugin.name)
        roots.append(plugin)
    with tempfile.TemporaryDirectory() as tmp:
        stage = folder if kind == "native" else Path(tmp)
        manifest = []
        for item in files:
            key = item["path"]
            dest = local(stage, key)
            dest.parent.mkdir(exist_ok=True, parents=True)
            if dest.exists():
                raise ValueError("重复资源 " + key)
            if key == "app.json":
                dest.write_text(dump(app), encoding="utf8")
            else:
                src = binary if key == MODULE else local(root, item["source"])
                shutil.copyfile(src, dest)
            manifest.append({"path": key, "source": key})
        if kind != "native":
            assets = stage / "assets.json"
            assets.write_text(dump({"files": manifest}), encoding="utf8")
            sp.run(
                [
                    PACK,
                    "build",
                    "--manifest",
                    assets,
                    "--output",
                    folder / "application.assets",
                ],
                check=True,
            )
            if language == "python":
                home = Path(os.path.expandvars(profile.get("python", sys.base_prefix)))
                standard_library = home / "python314.zip"
                if standard_library.is_file():
                    shutil.copyfile(standard_library, folder / standard_library.name)
                else:
                    shutil.copytree(
                        home / "Lib",
                        folder / "Lib",
                        ignore=shutil.ignore_patterns(
                            "__pycache__",
                            "site-packages",
                            "test",
                            "tests",
                            "idlelib",
                            "tkinter",
                            "turtledemo",
                        ),
                    )
                shutil.copytree(
                    home / "DLLs",
                    folder / "DLLs",
                    ignore=shutil.ignore_patterns(
                        "_test*", "_tkinter*", "tk*.dll", "tcl*.dll", "*.pdb"
                    ),
                )
                for f in ["python.exe", "python3.dll", "LICENSE.txt"]:
                    shutil.copyfile(home / f, folder / f)
                roots.append(folder / "python.exe")
                if "packages" in profile:
                    shutil.copytree(
                        local(root, profile["packages"]),
                        folder / "Lib/site-packages",
                        ignore=shutil.ignore_patterns("__pycache__"),
                    )
                search.extend([home, folder / "DLLs"])
                roots.extend(folder.rglob("*.pyd"))
                roots.extend((folder / "Lib").rglob("*.dll"))
                imports = python_imports(stage, script) | set(
                    profile.get("imports", [])
                )
                env = [
                    'set "PYTHONHOME=%~dp0"',
                    'set "PYTHONPATH="',
                    'set "PYTHONNOUSERSITE=1"',
                    'set "PYTHONDONTWRITEBYTECODE=1"',
                ]
    collect(folder, roots, search)
    if env:
        runtimes = list(folder.glob("python3??.dll"))
        if len(runtimes) != 1:
            raise ValueError("Python 插件与解释器版本冲突")
        probe = sp.run(
            [
                folder / "python.exe",
                "-I",
                "-B",
                "-c",
                "import importlib,sys; [importlib.import_module(m) for m in sys.argv[1:]]",
                *sorted(imports),
            ],
            cwd=folder,
            env=clean_env(folder),
            check=False,
            stderr=sp.PIPE,
        )
        if probe.returncode:
            raise ValueError(
                "随包 Python 导入失败 " + probe.stderr.decode(errors="replace")[-1200:]
            )
    if kind == "native" and not re.fullmatch(r"[\w ./-]+", cfg["page"]):
        raise ValueError("启动页面名称包含不支持的字符")
    lines = [
        "@echo off",
        "setlocal DisableDelayedExpansion",
        "chcp 65001 >nul",
        'cd /d "%~dp0"',
        'set "PATH=%SystemRoot%\\System32"',
        *env,
        sp.list2cmdline(args),
    ]
    (folder / "start.cmd").write_text("\n".join(lines) + "\n", encoding="utf8")
    meta = {
        "application": app["applicationId"],
        "version": version,
        "target": profile["target"],
        "kind": kind,
        "data": profile.get("data", "shared"),
        "logs": profile.get("logs", "full"),
        "args": args,
        "files": {
            p.relative_to(folder).as_posix(): digest(p)
            for p in folder.rglob("*")
            if p.is_file()
        },
    }
    (folder / "release.json").write_text(dump(meta), encoding="utf8")
    return meta


def clean_env(folder):
    env = {
        k: v
        for k, v in os.environ.items()
        if not k.startswith(("PYTHON", "LIBSIMPLE_", "STUDIO_"))
    }
    env.update(PATH=str(SYSTEM), PYTHONNOUSERSITE="1", PYTHONDONTWRITEBYTECODE="1")
    if (folder / "python.exe").exists():
        env["PYTHONHOME"] = str(folder)
    return env


def deploy(archive, version, out, plan, observe, restart, report):
    folder = out / "app"
    report["sha256"] = digest(archive)
    with zipfile.ZipFile(archive) as bundle:
        bundle.extractall(folder)
    report["stage"] = "version"
    meta = json.loads((folder / "release.json").read_bytes())
    if meta["version"] != version or meta["target"] != "windows-x64":
        raise ValueError("发布版本或架构不匹配")
    actual = {
        p.relative_to(folder).as_posix(): digest(p)
        for p in folder.rglob("*")
        if p.is_file() and p != folder / "release.json"
    }
    if actual != meta["files"]:
        raise ValueError("发布文件校验失败")
    report.update(application=meta["application"], version=version, runs=[])
    for index in range(1, 3 if restart else 2):
        run = out / f"run-{index}"
        run.mkdir()
        data = (run if meta["data"] == "fresh" else out) / "data"
        for folder_name in ("Desktop", "Documents", "Downloads"):
            (data / folder_name).mkdir(exist_ok=True, parents=True)
        report.update(stage="start", attempt=index)
        launch(folder, meta, run, data, plan, observe, report)
        if meta["logs"] == "summary":
            (run / "startup.log").unlink()
    report.update(status="pass", stage="complete")


def launch(folder, meta, out, data, plan, observe, report):
    import win32api
    import win32gui
    import win32process

    args = list(meta["args"])
    exe = local(folder, args[0])
    args[0] = str(exe)
    semantic = plan and plan.name.endswith(".semantic.json")
    if semantic:
        if meta["kind"] == "native":
            raise ValueError("语义回归需使用支持自动化端点的应用宿主")
        endpoint = "studio-" + uuid.uuid4().hex
        args.extend(["--automation", endpoint])
    if observe:
        args += ["--diagnostics", "--observe", observe]
    env = clean_env(folder)
    env.update(
        XDG_DATA_HOME=str(data), XDG_CONFIG_HOME=str(data), USERPROFILE=str(data)
    )
    log = out / "startup.log"
    with (
        log.open("wb") as stream,
        sp.Popen(
            args,
            cwd=folder,
            env=env,
            stdout=stream,
            stderr=sp.STDOUT,
            creationflags=sp.CREATE_NO_WINDOW,
        ) as proc,
    ):
        windows = []

        def visit(hwnd, _):
            if (
                win32gui.IsWindowVisible(hwnd)
                and win32process.GetWindowThreadProcessId(hwnd)[1] == proc.pid
            ):
                windows.append(hwnd)
            return True

        try:
            deadline = time.monotonic() + 20
            while not windows:
                if proc.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(
                        f"启动失败 {proc.poll()} "
                        + log.read_text(encoding="utf8", errors="replace")[-800:]
                    )
                time.sleep(0.1)
                win32gui.EnumWindows(visit, None)
            handle = win32api.OpenProcess(0x410, False, proc.pid)
            try:
                image = Path(win32process.GetModuleFileNameEx(handle, 0))
            finally:
                handle.Close()
            if not image.samefile(exe) or digest(image) != meta["files"][exe.name]:
                raise RuntimeError("实际运行文件不一致")
            identity = {"pid": proc.pid, "image": image.name, "sha256": digest(image)}
            if "application.assets" in meta["files"]:
                identity["assets"] = meta["files"]["application.assets"]
            report["runs"].append(identity)
            if semantic:
                report["stage"] = "regression"
                if INSTALLED:
                    peer = BUILD / "simple-native-devtools.exe"
                else:
                    sys.path.insert(0, str(BUILD))
                    peer = (
                        BUILD
                        / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools.exe"
                    )
                from native_gui_automation import Client

                steps = json.loads(plan.read_bytes())
                if not isinstance(steps, list) or not steps:
                    raise ValueError("语义计划需要非空步骤数组")
                while b'"kind":"automation"' not in log.read_bytes():
                    if time.monotonic() >= deadline or proc.poll() is not None:
                        raise RuntimeError("未收到应用自动化就绪信号")
                    time.sleep(0.05)
                identity["steps"] = []
                with Client.connect(
                    meta["application"], endpoint, devtools=peer
                ) as client:
                    for step in steps:
                        target = step["id"]
                        operation = step["op"]
                        result = {"id": target, "op": operation, "status": "error"}
                        identity["steps"].append(result)
                        index = step.get("window", 0)
                        until = time.monotonic() + 10
                        while len(available := client.windows()) <= index:
                            if time.monotonic() >= until:
                                raise RuntimeError(f"等待窗口 {index} 超时")
                            time.sleep(0.05)
                        window = available[index]
                        locator = window.locator(automation_id=target)
                        try:
                            if operation == "invoke":
                                locator.wait("enabled", timeout=10).invoke()
                            elif operation == "set":
                                locator.wait("visible", timeout=10).set_value(
                                    step["value"]
                                )
                            elif operation == "wait":
                                value = step.get("value")
                                locator.wait(
                                    lambda n: (
                                        n["visible"]
                                        and (value is None or n["value"] == value)
                                    ),
                                    timeout=10,
                                )
                            else:
                                raise ValueError("未知语义操作 " + operation)
                        except (
                            LookupError,
                            RuntimeError,
                            ValueError,
                            OSError,
                        ) as error:
                            raise RuntimeError(
                                f"{operation} {target} 失败    {error}"
                            ) from error
                        result["status"] = "pass"
            elif plan:
                report["stage"] = "regression"
                sp.run(
                    [
                        sys.executable,
                        "-B",
                        Path(__file__).with_name("studio_ci.py"),
                        "run",
                        plan,
                        "--out",
                        out / "results",
                    ],
                    env=dict(
                        os.environ, STUDIO_DEPLOY=str(out), STUDIO_PID=str(proc.pid)
                    ),
                    check=True,
                )
            else:
                time.sleep(1)
            if proc.poll() is not None:
                raise RuntimeError(f"应用提前退出 {proc.returncode}")
        finally:
            windows.clear()
            win32gui.EnumWindows(visit, None)
            for hwnd in windows:
                win32gui.PostMessage(hwnd, 0x10, 0, 0)
            try:
                proc.wait(timeout=6)
            except sp.TimeoutExpired:
                proc.kill()
                raise
    if proc.returncode:
        raise RuntimeError(f"应用关闭失败 {proc.returncode}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    pack = commands.add_parser("pack")
    pack.add_argument("project", type=Path)
    pack.add_argument("profile", type=Path)
    run = commands.add_parser("deploy")
    run.add_argument("archive", type=Path)
    run.add_argument("--version", required=True)
    run.add_argument("--plan", type=Path)
    run.add_argument("--restart", action="store_true")
    run.add_argument("--observe", default="")
    for sub in [pack, run]:
        sub.add_argument("--out", type=Path, required=True)
    a = parser.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True)
    report = {"status": "error", "stage": "build" if a.action == "pack" else "transfer"}
    try:
        if a.action == "pack":
            profile = json.loads(a.profile.read_bytes())
            with tempfile.TemporaryDirectory() as tmp:
                meta = package(a.project.resolve(), profile, Path(tmp))
                archive = shutil.make_archive(str(out / "application"), "zip", tmp)
                report.update(
                    status="pass", version=meta["version"], sha256=digest(Path(archive))
                )
        else:
            deploy(a.archive, a.version, out, a.plan, a.observe, a.restart, report)
    except (
        OSError,
        ImportError,
        SyntaxError,
        RuntimeError,
        ValueError,
        KeyError,
        TypeError,
        sp.SubprocessError,
        zipfile.BadZipFile,
    ) as error:
        report["message"] = str(error)
    finally:
        (out / "status.json").write_text(dump(report), encoding="utf8")
        print(dump(report))
    return int(report["status"] != "pass")


if __name__ == "__main__":
    sys.exit(main())
