"""Read-only project evidence. Paths come exclusively from the local inventory."""

import ast
import difflib
import hashlib
import json
import re
from pathlib import Path

from authoring import Plan, gui_files, imported_pages, local, parse


def scripts(name, text):
    lines = text.splitlines()
    if name.endswith(".py"):
        try:
            tree = ast.parse(text)
        except SyntaxError as exc:
            yield exc.lineno, "syntax", exc.msg
            return
        for item in ast.walk(tree):
            if isinstance(item, ast.ClassDef):
                yield item.lineno, "class", item.name
                for field in item.body:
                    if isinstance(field, (ast.Assign, ast.AnnAssign)):
                        yield field.lineno, "field", lines[field.lineno - 1].strip()
            elif isinstance(item, (ast.FunctionDef, ast.AsyncFunctionDef)):
                action = any(
                    ast.unparse(d).startswith("action") for d in item.decorator_list
                )
                yield (
                    item.lineno,
                    "action" if action else "function",
                    item.name + "(" + ast.unparse(item.args) + ")",
                )
    for i, line in enumerate(lines, 1):
        if re.search(
            r"call_service\(|:call\(|:connect\(|\.kind\s*=|ScriptResultSchema::", line
        ):
            yield i, "service candidate", line.strip()
        elif name.endswith(".lua") and re.search(
            r"\bfunction\b|simple\.model|\.actions[.:]|\w+\s*=", line
        ):
            yield i, "lua declaration or assignment", line.strip()


class Project:
    def __init__(self, root, scope, diagnose=False, inspect=True):
        self.root = Path(root)
        self.scope = scope
        self.files = {
            p.as_posix()
            for p in (gui_files(self.root) if inspect else ())
            if not scope or p.as_posix() == scope
        }
        if inspect and not scope:
            for p in self.root.rglob("*"):
                rel = p.relative_to(self.root)
                if any(
                    d.startswith((".", "build")) or d in ("node_modules", "__pycache__")
                    for d in rel.parts
                ):
                    continue
                if p.suffix in (".lua", ".py", ".cpp", ".hpp") or rel.as_posix() in (
                    "assets.json",
                    "app.json",
                    "studio.json",
                ):
                    self.files.add(rel.as_posix())
        self.plan = Plan(self.root)
        self.versions = {}
        self.pages = {}
        self.live = {}
        try:
            snapshot = parse(
                {}, workbench=str(root), scope=scope, diagnose=diagnose, inspect=inspect
            )
        except (OSError, ValueError):
            snapshot = {"connected": False, "source": "工作台不可用，仅磁盘"}
        self.reports = snapshot.pop("reports", {})
        self.snapshot = snapshot
        for name, item in list(snapshot.get("documents", {}).items()):
            if name not in self.files:
                del snapshot["documents"][name]
                continue
            data = item.pop("text")
            self.live[name] = data
            item["version"] = self.versions[name] = (
                f"editor:{item['revision']}:"
                + hashlib.sha256(data.encode()).hexdigest()[:16]
            )
        if snapshot.get("active") not in self.live:
            for key in ("active", "selection", "property", "designer"):
                snapshot.pop(key, None)
        elif len(snapshot["selection"]["text"]) > 4000:
            snapshot["selection"]["text"] = snapshot["selection"]["text"][:4000] + "…"

    def diagnose(self, topic):
        if topic == "release":
            import studio_project as projects
            from release_panel import PROFILE, settings

            try:
                plan, profile, _ = settings(self.root)
                cfg = projects.load(plan)
                app = json.loads(plan.read("app.json"))
                rows = projects.assets(plan)["files"]
                errors = projects.manifest_errors(self.root, cfg, app, rows)
                if cfg["configuration"] != "Release":
                    errors.append("发布需切换到 Release")
                for key in ("plan", "packages"):
                    if profile.get(key):
                        path = local(self.root, profile[key])
                        if not (path.is_file() if key == "plan" else path.is_dir()):
                            errors.append("缺少 " + key)
                return {
                    "source": "disk",
                    "profile": PROFILE if plan.before[PROFILE] else "内置默认",
                    "target": profile["target"],
                    "version": profile["version"],
                    "data": profile.get("data", "shared"),
                    "logs": profile.get("logs", "full"),
                    "configuration": cfg["configuration"],
                    "kind": cfg["kind"],
                    "entry": cfg["page"],
                    "resources": len(rows),
                    "issues": errors,
                    "limits": "仅检查清单、资源、配置与计划，不验证外部环境或执行构建",
                }
            except (OSError, KeyError, TypeError, AttributeError, ValueError) as exc:
                return {
                    "source": "disk",
                    "error": str(exc)
                    if isinstance(exc, ValueError)
                    else "工程或发布清单缺失或无效",
                }
        if not self.snapshot["connected"]:
            return {"connected": False, "reason": "工作台不可用，无实时数据"}
        data = self.reports.get(topic)
        if data is None:
            return {
                "connected": True,
                "available": False,
                "reason": "本轮没有此取样，不能推断当前状态",
            }
        if topic == "console":
            data["lastOutput"] = data["lastOutput"][-12000:]
        return {"connected": True, "source": "workbench", "report": data}

    def read(self, name):
        if name not in self.versions:
            file = local(self.root, name)
            if not file.is_file() or file.stat().st_size > 2 * 1024 * 1024:
                raise ValueError("unavailable")
            data = self.plan.read(name)
            if data is None:
                raise ValueError("missing")
            self.versions[name] = (
                "disk:" + hashlib.sha256(data.encode()).hexdigest()[:16]
            )
        return self.live[name] if name in self.live else self.plan.before[name]

    def query(self, view, file, query, start):
        if file and file not in self.files:
            return "文件未授权或不存在。请用 files 查询本轮范围。"
        if view == "diff":
            if file not in self.live:
                return "没有该文件的工作台快照"
            disk = self.plan.read(file) or ""
            return {
                "version": self.versions[file],
                "diff": "".join(
                    difflib.unified_diff(
                        disk.splitlines(True),
                        self.live[file].splitlines(True),
                        "disk",
                        "editor",
                    )
                )[:12000],
            }
        if view == "lines" and not file:
            return "请指定相对文件名"
        rows = []
        size = 0
        count = 0
        skipped = []
        names = sorted(self.files) if not file else [file]
        if view in ("nodes", "styles", "components"):
            for name in sorted(self.files) if view == "components" else names:
                if not name.endswith(".gui") or name in self.pages:
                    continue
                try:
                    self.pages[name] = parse({name: self.read(name)}, details=True)[
                        name
                    ]
                except (OSError, ValueError):
                    skipped.append(name)
        for name in names:
            if view == "files":
                items = [(1, "file", name)]
            elif view in ("nodes", "styles", "components"):
                if name not in self.pages:
                    continue
                page = self.pages[name]
                raw = self.read(name).encode()
                if view == "components":
                    items = [(1, "imports", page["imports"])]
                    items.extend(
                        (raw.count(b"\n", 0, b) + 1, "definition", n)
                        for n, b, _ in page["definitions"]
                    )
                    missing = set()
                    visible = {
                        Path(p).as_posix()
                        for p in imported_pages(
                            {str(Path(k)): v for k, v in self.pages.items()},
                            str(Path(name)),
                            missing=missing,
                        )
                    }
                    if missing:
                        skipped.append(name + " (导入不完整)")
                    for n, b, _, instance in page["references"]:
                        definitions = sorted(
                            p
                            for p in visible
                            if any(d[0] == n for d in self.pages[p]["definitions"])
                        )
                        if definitions or query == n:
                            items.append(
                                (
                                    raw.count(b"\n", 0, b) + 1,
                                    "reference",
                                    {
                                        "type": n,
                                        "name": instance,
                                        "definitions": definitions,
                                    },
                                )
                            )
                else:
                    items = (
                        (raw.count(b"\n", 0, d["byte"]) + 1, view, d)
                        for d in page[view]
                    )
            else:
                if view == "scripts" and name.endswith((".gui", ".json")):
                    continue
                try:
                    data = self.read(name)
                except (OSError, ValueError):
                    skipped.append(name)
                    continue
                if view == "scripts":
                    items = scripts(name, data)
                else:
                    items = (
                        (n, "source", v) for n, v in enumerate(data.splitlines(), 1)
                    )
            for line, kind, value in items:
                text = (
                    value
                    if isinstance(value, str)
                    else json.dumps(value, ensure_ascii=False)
                )
                if query.casefold() not in text.casefold():
                    continue
                count += 1
                if count < start:
                    continue
                if size >= 12000 or len(rows) >= 80:
                    return {"rows": rows, "next": count, "skipped": skipped}
                size += len(text)
                rows.append(
                    {
                        "file": name,
                        "line": line,
                        "version": self.versions.get(name),
                        "kind": kind,
                        "value": value if len(text) <= 1800 else text[:1800] + "…",
                    }
                )
        return {"rows": rows, "next": None, "skipped": skipped}
