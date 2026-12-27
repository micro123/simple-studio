"""One explicitly launched, disposable project-center session."""

import ast
import json
import os
import subprocess
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path

import studio_project as projects
from authoring import atomic, dump, local


def service_call(services, request, lua):
    """Generate a snippet for the scalar and batch contracts of Studio services."""

    def label(schema):
        name = schema["kind"]
        if name == "array" and "element" in schema:
            name = label(schema["element"]) + "[]"
        return name + ("?" if schema.get("nullable") else "")

    if not request.strip():
        lines = ["输入服务、方法和 JSON 参数，例如 counter.math balance [3200, -78]"]
        for service in services.values():
            lines.append(f"{service['name']}    v{service['version']}")
            for name, method in service["methods"].items():
                lines.append(
                    f"    {name}({label(method['arguments'])}) → {label(method['result'])}"
                    + ("    写入" if method["mutating"] else "")
                )
        return "\n".join(lines) if services else "等待宿主报告已注册的服务"
    parts = request.split(maxsplit=2)
    if len(parts) != 3:
        raise ValueError("请输入服务、方法和 JSON 参数")
    name, method, raw = parts
    if name not in services or method not in services[name]["methods"]:
        raise ValueError("当前运行版本没有此服务或方法")
    schema = services[name]["methods"][method]["arguments"]

    def literal(value, spec, path):
        if spec["kind"] == "array" and "element" in spec:
            if type(value) is list:
                if lua and not value:
                    raise ValueError("Lua 空表没有明确的数组类型")
                body = ", ".join(
                    literal(v, spec["element"], f"{path}[{i}]")
                    for i, v in enumerate(value)
                )
                return ("{" + body + "}") if lua else ("[" + body + "]")
        elif spec["kind"] == "int64":
            if type(value) is int and spec.get("min", -(2**63)) <= value <= spec.get(
                "max", 2**63 - 1
            ):
                return "math.mininteger" if lua and value == -(2**63) else str(value)
        else:
            raise ValueError("当前生成器不支持 " + label(spec))
        raise ValueError(f"{path} 需要 {label(spec)}，请核对类型和范围")

    argument = literal(json.loads(raw), schema, "参数")
    service, action = (json.dumps(s, ensure_ascii=False) for s in (name, method))
    if lua:
        return f"""self:connect({service}, function(self, service)
  self:call(service, {action}, {argument}, function(self, result)
    self:release(service)
    -- 在这里使用 result
  end)
end)"""
    return f"result = await self.call_service({service}, {action}, {argument})"


class NativeBuild:
    """One immutable set of native inputs, compiled away from the running host."""

    @staticmethod
    def inputs(project, cfg, app):
        files = {
            file.relative_to(project).as_posix(): file.read_bytes()
            for file in sorted((project / "native").rglob("*"))
            if file.is_file()
        }
        return (
            files,
            projects.sdk_directory(cfg),
            cfg.get("toolchain", ""),
            cfg["configuration"],
            app.get("module"),
            app["script"].get("services"),
        )

    def __init__(self, inputs, number):
        self.inputs = inputs
        self.number = number
        self.folder = tempfile.TemporaryDirectory(prefix="studio-native-")
        self.root = Path(self.folder.name).resolve()
        self.log = self.root / "build.log"
        self.position = None
        files, sdk, toolchain, config, _, _ = inputs
        self.binary = self.root / ("build-" + config) / projects.MODULE
        for name, data in files.items():
            target = local(self.root, name)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
        self.started = time.monotonic()
        with self.log.open("wb") as stream:
            self.child = subprocess.Popen(
                [
                    os.environ["STUDIO_PYTHON"],
                    "-B",
                    __file__,
                    self.root,
                    sdk,
                    config,
                    toolchain,
                ],
                stdout=stream,
                stderr=subprocess.STDOUT,
                env=dict(os.environ, VSLANG="1033"),
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )

    def result(self):
        self.elapsed = f"{time.monotonic() - self.started:.2f} s"
        if not self.child.returncode and self.binary.is_file():
            return ""
        text = self.log.read_bytes().decode(errors="replace").replace("\\", "/")
        text = text.replace(self.root.as_posix() + "/", "")
        result = projects.build_location(text, self.inputs[0])
        if result:
            line, self.position = result
            return line + "\n\n" + text[-3500:]
        return text[-3500:] or "未生成服务模块"

    def cleanup(self):
        self.child.wait()
        self.folder.cleanup()


class LiveSession:
    def __init__(self, project, app, manifest, build=None):
        self.build = build
        self.native_stamps = None
        self.recovered = False
        self.project = project
        self.entry = app["script"]["entry"]
        self.page = app["windows"][0]["page"]
        self.pages = [window["page"] for window in app["windows"]]
        self.desktop = app["script"].get("desktop", False)
        self.rules = app["script"].get("live", {}).get("rules")
        self.modules = (
            {self.rules, *app["script"].get("live", {}).get("modules", [])}
            if self.rules
            else set()
        )
        self.extension = Path(self.entry).suffix
        self.config = {
            key: (project / key).read_bytes() if (project / key).is_file() else None
            for key in ("app.json", "assets.json", "studio.json")
        }
        self.folder = tempfile.TemporaryDirectory(prefix="studio-live-")
        self.root = Path(self.folder.name).resolve()
        self.session = self.root.name
        self.sources = {}
        self.stamps = {}
        self.saved = self.script = 1
        self.active = 0
        self.files = [self.entry, *self.pages]
        self.changed = {name: 1 for name in self.files}
        self.state = "正在启动"
        self.duration = "—"
        self.issue = ""
        self.position = None
        self.revoked = False
        self.restart = ""
        self.draft = None
        try:
            files = []
            for row in manifest["files"]:
                name = row["path"]
                target = local(self.root, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                if name == "app.json":
                    target.write_text(dump(app), encoding="utf-8")
                elif name == projects.MODULE and build:
                    shutil.copy2(build.binary, target)
                else:
                    source = local(project, row["source"])
                    if name.endswith((".gui", self.extension)):
                        self.sources[name] = row["source"]
                        self.stamps[name] = self.stamp(source)
                    target.write_bytes(source.read_bytes())
                files.append(dict(path=name, source=name))
            if not self.modules.issubset(self.sources):
                raise ValueError("联调清单缺少业务规则")
            if not all(name in self.sources for name in self.files):
                raise ValueError("联调清单缺少入口脚本或页面")
            (self.root / "assets.json").write_text(
                dump(dict(files=files)), encoding="utf-8"
            )
            (self.root / ".studio-live").touch()
        except Exception:
            self.folder.cleanup()
            raise

    def native_changes(self):
        stamps = {
            p.relative_to(self.project).as_posix(): self.stamp(p)
            for p in (self.project / "native").rglob("*")
            if p.is_file()
        }
        if stamps == self.native_stamps:
            return ""
        previous, self.native_stamps = self.native_stamps, stamps
        files = self.build.inputs[0]
        if files.keys() != stamps.keys() or any(
            (self.project / name).read_bytes() != data for name, data in files.items()
        ):
            return "原生源码已修改    点击重启联调构建"
        return "原生源码与运行版本一致" if previous is not None else ""

    def checkpoint(self):
        # Freeze exactly the last presented files, including changes since launch.
        if self.active > 1:
            for name in self.sources:
                shutil.copyfile(
                    self.root / ".studio-updates" / str(self.active) / name,
                    self.root / name,
                )
        for name in (".studio-version", ".studio-close", ".studio-draft"):
            (self.root / name).unlink(missing_ok=True)
        shutil.rmtree(self.root / ".studio-updates", ignore_errors=True)
        self.recovered = True
        self.saved = self.script = 1
        self.active = 0
        self.changed.clear()
        self.files = [self.entry, *self.pages]
        self.state = "正在恢复"
        self.issue, self.position, self.duration = "", None, "—"

    def imports(self, text):
        if self.extension == ".lua":
            literal = r"""\brequire\s*(?:\(\s*["']([a-zA-Z_][.\w]*)["']\s*\)|["']([a-zA-Z_][.\w]*)["'])"""
            if re.search(r"\brequire\b", re.sub(literal, "", text)) or re.search(
                r"\b(?:dofile|loadfile|load)\s*\(", text
            ):
                raise RuntimeError("动态加载需要重启联调")
            return [
                (a or b).replace(".", "/") + ".lua"
                for a, b in re.findall(literal, text)
            ]
        try:
            tree = ast.parse(text)
        except SyntaxError:
            return []  # The host supplies the authoritative diagnostic.
        files = []
        for node in ast.walk(tree):
            if isinstance(node, ast.ImportFrom) and node.level:
                if node.module:
                    files.append(node.module.replace(".", "/") + ".py")
                else:
                    files.extend(alias.name + ".py" for alias in node.names)
            elif isinstance(node, (ast.Import, ast.ImportFrom)):
                names = (
                    [node.module]
                    if isinstance(node, ast.ImportFrom)
                    else [a.name for a in node.names]
                )
                if any(
                    n.split(".")[0] not in sys.stdlib_module_names and n != "simple"
                    for n in names
                ):
                    raise RuntimeError("外部模块需要重启联调，项目内模块请使用相对导入")
            elif isinstance(node, ast.Call) and (
                getattr(node.func, "id", "") in ("__import__", "exec", "eval")
                or getattr(node.func, "attr", "") == "import_module"
            ):
                raise RuntimeError("动态加载需要重启联调")
        return files

    @staticmethod
    def stamp(path):
        stat = path.stat()
        return stat.st_mtime_ns, stat.st_size, stat.st_ino

    def sync(self):
        if self.revoked or self.recovered:
            return False
        if not (self.root / ".studio-live").is_file():
            self.revoked = True
            self.state = "正在撤销"
            self.issue = ""
            self.position = None
            return True
        try:
            for key, original in self.config.items():
                path = self.project / key
                if (path.read_bytes() if path.is_file() else None) != original:
                    self.files = [key]
                    raise RuntimeError(key + " 已更改，请重启联调")
            paths = {k: local(self.project, v) for k, v in self.sources.items()}
            stamps = {}
            for name, path in paths.items():
                if not path.is_file():
                    self.files = [name]
                    self.position = self.sources[name], 0, 1
                    raise FileNotFoundError("缺少项目文件 " + self.sources[name])
                stamps[name] = self.stamp(path)
            changed = [k for k, v in stamps.items() if self.stamps[k] != v]
            if not changed and self.state not in ("同步失败", "需要重启"):
                return False
            self.files = changed or self.files
            scripts = [name for name in changed if name.endswith(self.extension)]
            if self.modules and any(
                name not in self.modules
                and paths[name].read_bytes() != (self.root / name).read_bytes()
                for name in scripts
            ):
                raise RuntimeError(
                    "入口或生命周期发生变化，请保留草稿后重启联调"
                    if self.desktop
                    else "入口或生命周期发生变化，需重启联调"
                )
            version = self.saved + 1
            dest = self.root / ".studio-updates" / str(version)
            # The host only opens published versions. A partial copy is retried.
            for name, source in paths.items():
                target = local(dest, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                data = source.read_bytes()
                if (
                    scripts
                    and name.endswith(self.extension)
                    and (not self.modules or name in self.modules)
                ):
                    for dep in self.imports(data.decode("utf-8-sig")):
                        if self.modules:
                            raise RuntimeError("规则引用其他文件需要重启联调")
                        if dep not in paths:
                            raise RuntimeError(
                                "依赖 " + dep + " 未纳入当前快照，请登记后重启联调"
                            )
                target.write_bytes(data)
            if any(self.stamp(v) != stamps[k] for k, v in paths.items()):
                return False
            script = (
                version
                if (self.modules.intersection(scripts) if self.modules else scripts)
                else self.script
            )
            updates = self.changed | {name: version for name in changed}
            files = list(updates) or self.files
            atomic(
                self.root / ".studio-version",
                dump(dict(version=version, script=script, files=files)),
            )
        except (OSError, ValueError, RuntimeError) as error:
            state = "需要重启" if isinstance(error, RuntimeError) else "同步失败"
            if self.state == state and self.issue == str(error):
                return False
            self.state = state
            self.duration = "—"
            self.issue = str(error)
            if not isinstance(error, FileNotFoundError):
                self.position = None
            return True
        self.saved, self.script, self.stamps = version, script, stamps
        self.files, self.changed = files, updates
        self.issue, self.position, self.duration = "", None, "—"
        self.state = "已保存"
        return True

    def receive(self, row):
        if row.get("session") != self.session:
            return False
        version = row.get("version")
        state = row.get("state")
        if state == "revoked":
            self.folder.cleanup()
            self.revoked = True
            self.state = "已撤销"
            self.issue, self.position = "", None
            return True
        if (
            self.revoked
            or type(version) is not int
            or not self.active < version <= self.saved
        ):
            return False
        if state == "applied":
            self.active = version
            self.changed = {k: v for k, v in self.changed.items() if v > version}
            if self.changed:
                self.files = list(self.changed)
        if state in ("applied", "rejected", "received", "waiting"):
            # Keep the currently mounted files and every not-yet-consumed version.
            updates = self.root / ".studio-updates"
            if updates.is_dir():
                for folder in updates.iterdir():
                    if (
                        folder.name.isdecimal()
                        and int(folder.name) < version
                        and int(folder.name) != self.active
                    ):
                        shutil.rmtree(folder, ignore_errors=True)
        if version != self.saved or self.state in ("同步失败", "需要重启"):
            return state == "applied"
        progress = {
            "received": "宿主已接收",
            "waiting": "等待动作结束",
            "dialog": "等待确认结束",
            "composing": "等待输入完成",
        }
        if state in progress:
            self.state = progress[state]
            return True
        if state not in ("applied", "rejected"):
            return False
        self.duration = f"{row['duration_ns'] / 1e6:.1f} ms"
        if state == "applied":
            self.state = "已生效"
            return True
        self.state = "更新失败"
        source = row.get("source") or {}
        name = source.get("file", "").replace("\\", "/")
        name = name.removeprefix("application:").lstrip("/")
        target = max(
            (
                f
                for f in self.sources
                if name == f or name.endswith("/" + f) or f.endswith("/" + name)
            ),
            key=len,
            default=self.entry,
        )
        message = row.get("message", "")
        line = source.get("line", 0)
        # A contract failure can point only to the validator in the unchanged
        # entry. Open the changed candidate and keep the validator stack below.
        candidates = self.modules.intersection(self.files)
        if self.active and target == self.entry and len(candidates) == 1:
            target = next(iter(candidates))
            line = 0
            message = "未通过模型恢复或规则检查，保留上一版。\n" + message
        file = self.sources[target]
        if not self.active and self.build and not line:
            services = self.build.inputs[-1] or []
            if any(name in message for name in services):
                file = "app.json"
                line = next(
                    (
                        i
                        for i, text in enumerate(
                            self.config[file].decode().splitlines(), 1
                        )
                        if any(name in text for name in services)
                    ),
                    0,
                )
        self.position = file, line, source.get("column", 1)
        message = message.replace(str(self.root) + "/", "")
        message = re.sub(r"(?:\.\.\.[^\n]*?/)?[.]studio-updates/\d+/", "", message)
        self.issue = (
            file
            + (f" · 第 {line} 行" if line else "")
            + "\n"
            + message.replace(str(self.root), "项目")[:2000]
        )
        return True


if __name__ == "__main__":
    projects.build(
        Path(sys.argv[1]),
        dict(
            sdk=sys.argv[2],
            configuration=sys.argv[3],
            toolchain=sys.argv[4],
            kind="mixed",
        ),
    )
