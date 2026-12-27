"""Simple Studio project creation, source operations and explicit launch."""

import argparse
import csv
import re
import hashlib
import filecmp
import json
import os
import shutil
import subprocess as sp
import sys
import signal
import tempfile
from textwrap import dedent
from pathlib import Path

from minimal_project import preview
from authoring import (
    BUILD,
    INSTALLED,
    ROOT,
    STATE,
    Plan,
    atomic,
    dump,
    edit,
    identifier,
    local,
    pages_of,
    parse,
    references,
)

CONFIG = "studio.json"
COUNTER = ROOT / "examples/counter"
TEMPLATES = ROOT / "templates"
MODULE = "studio.counter.math-1.0.0.lsplugin"
HOST = BUILD / "_deps/libsimple/tools/simple-app-host/simple-app-host"
HOST_OPTIONS = ["--renderer", "software"]
if os.name == "nt":
    HOST = BUILD / "simple-app-host.exe" if INSTALLED else HOST.with_suffix(".exe")
    if not INSTALLED and (BUILD / "host/simple-app-host.exe").is_file():
        HOST = BUILD / "host/simple-app-host.exe"
STYLES = dict(
    blank="空白",
    settings="设置",
    dashboard="仪表盘",
    ledger="账本",
    tool="工具",
    windows="多窗",
    detail="主从",
    analysis="分析",
)
SCRIPT_STYLES = {"tool", "windows", "detail"}
KINDS = ("python", "lua", "native", "mixed")


def settings(kind, pages):
    return {
        "version": 1,
        "kind": kind,
        "pages": pages,
        "page": pages[0],
        "configuration": "Release",
        "sdk": "source" if (BUILD / "StudioSource.cmake").is_file() else "installed",
        "host": "",
        "preview_host": "",
        "target": "application",
    }


def assets(plan):
    raw = plan.read("assets.json")
    if raw:
        return json.loads(raw)
    app = json.loads(plan.read("app.json"))
    if (
        len(app["windows"]) != 1
        or "module" in app
        or "assembly" in app
        or "script" not in app
    ):
        raise ValueError("完整工程需要 assets.json")
    entry = app["script"]["entry"]
    if (
        entry not in ("model.py", "model.lua")
        or app["windows"][0]["page"] != "Main.gui"
    ):
        raise ValueError("三文件工程需要 Main.gui 和 model.py 或 model.lua")
    return {"files": [dict(path=f, source=f) for f in ("app.json", "Main.gui", entry)]}


def load(plan):
    raw = plan.read(CONFIG)
    if not raw:
        if plan.read("assets.json") or not plan.read("app.json"):
            raise ValueError("缺少 studio.json，请先迁移项目配置")
        entry = assets(plan)["files"][-1]["path"]
        data = settings("python" if entry.endswith(".py") else "lua", ["Main.gui"])
    else:
        data = json.loads(raw)
    if data["version"] != 1:
        raise ValueError("请先迁移 studio.json")
    if (
        data["kind"] not in KINDS
        or data["configuration"] not in ("Debug", "Release")
        or data["target"] not in ("application", "design", "preview")
        or not isinstance(data["pages"], list)
        or data["page"] not in data["pages"]
    ):
        raise ValueError("studio.json 中的入口、项目类型或构建配置无效")
    for page in data["pages"]:
        if not plan.read(page):
            raise ValueError("缺少页面 " + page)
    return data


def sdk_directory(data):
    if data["sdk"] == "installed":
        return os.environ.get(
            "STUDIO_SDK", str(BUILD.parent / "sdk/lib/cmake/libsimple")
        )
    return data["sdk"]


PYTHON_BALANCE = "    async def balance(self, amounts):\n        return sum(amounts)\n"
NATIVE_BALANCE = PYTHON_BALANCE.replace(
    "sum(amounts)", 'await self.call_service("counter.math", "balance", amounts)'
)


def balance_module(method):
    return dedent(method).replace("self", "model")


def ledger(plan, kind):
    if kind == "native":
        raise ValueError("账本模板支持 Python、Lua 或 Python + C++")
    source = ROOT / "examples/books"
    app = json.loads((source / "app.json").read_text())
    # Give each generated ledger its own persistent data directory.
    suffix = hashlib.sha256(os.fsencode(plan.root.resolve())).hexdigest()[:12]
    app["applicationId"] = "studio.books." + suffix
    pages = [w["page"] for w in app["windows"]]
    for page in pages:
        layout = (source / page).read_text()
        profile = Path(page).with_suffix(".preview.json").name
        preview_data = json.loads((source / profile).read_text())
        if kind == "lua":
            # The in-memory Lua example has no file picker or CSV operations.
            layout = "".join(
                line
                for line in layout.splitlines(True)
                if not any(
                    op in line for op in ("script.export_csv()", "script.load_csv()")
                )
            )
            for action in ("export_csv", "load_csv"):
                preview_data["bindings"]["commands"].pop(action, None)
        plan.put(page, layout)
        plan.put(profile, dump(preview_data))
    if kind == "lua":
        app["script"]["entry"] = "books.lua"
        plan.put("books.lua", (TEMPLATES / "books.lua").read_text())
    else:
        model = (
            (source / "books.py")
            .read_text()
            .replace('"studio.books"', json.dumps(app["applicationId"]))
        )
        if kind == "mixed":
            model = model.replace(PYTHON_BALANCE, NATIVE_BALANCE)
        plan.put("books.py", model)
    plan.put("Notice.gui", (source / "Notice.gui").read_text())
    rules = "rules.lua" if kind == "lua" else "rules.py"
    app["script"]["live"]["rules"] = rules
    plan.put(rules, ((TEMPLATES if kind == "lua" else source) / rules).read_text())
    files = ["app.json", app["script"]["entry"], rules, "Notice.gui", *pages]
    if kind == "mixed":
        native(plan, app, files)
    plan.put("app.json", dump(app))
    plan.put("assets.json", dump({"files": [dict(path=f, source=f) for f in files]}))
    plan.put(CONFIG, dump(settings(kind, pages)))


def scripted(plan, kind, style):
    entry = "model.py" if kind == "python" else "model.lua"
    pages = ["Main.gui"]
    app = json.loads((COUNTER / "app.json").read_text())
    del app["assembly"]
    app["applicationId"] = "studio." + style
    app["script"]["entry"] = entry
    window = app["windows"][0]
    window.update(title="Studio " + style.title(), width=480, height=300)
    if style == "windows":
        pages.append("Details.gui")
        app["windows"].append(
            window
            | dict(id="details", owner="main", page="Details.gui", title="Details")
        )
    for page in pages:
        source = style if page == "Main.gui" else "child"
        plan.put(page, (TEMPLATES / (source + ".gui")).read_text())
        plan.put(
            Path(page).with_suffix(".preview.json").name,
            (TEMPLATES / (style + ".preview.json")).read_text(),
        )
    plan.put(entry, (TEMPLATES / (style + Path(entry).suffix)).read_text())
    plan.put("app.json", dump(app))
    plan.put(CONFIG, dump(settings(kind, pages)))
    plan.put(
        "assets.json",
        dump({"files": [dict(path=f, source=f) for f in ["app.json", entry, *pages]]}),
    )


def new(plan, kind, style):
    if kind not in KINDS or style not in STYLES:
        raise ValueError("无效的语言或模板")
    if plan.root.exists() and any(plan.root.iterdir()):
        raise ValueError("请选择空目录")
    if style in SCRIPT_STYLES:
        if kind not in ("python", "lua"):
            raise ValueError("工具、多窗与主从请选择 Python 或 Lua，可再添加原生模块")
        return scripted(plan, kind, style)
    if style == "analysis" and kind != "mixed":
        raise ValueError("信号分析请选择混合（Lua + C++）")
    if style == "ledger":
        return ledger(plan, kind)
    lang = "py" if kind == "python" else "lua"
    script = "model." + lang
    pages = ["Main.gui", "Settings.gui"]
    compact = kind in ("lua", "python") and style == "blank"
    if compact:
        pages = ["Main.gui"]
    cfg = settings(kind, pages)
    app = json.loads((COUNTER / "app.json").read_text())
    app.update(applicationId="studio.example")
    app["windows"][0].update(title="Studio Application", width=480, height=340)
    files = ["app.json", "startup.xml", *pages]
    if compact:
        del app["assembly"]
    else:
        plan.put("startup.xml", (COUNTER / "startup.xml").read_text())
    if kind == "native":
        del app["script"]
        plan.put("native/main.cpp", (TEMPLATES / "native.cpp").read_text())
        plan.put("native/CMakeLists.txt", (TEMPLATES / "project.cmake").read_text())
    else:
        app["script"]["entry"] = script
        files.append(script)
        plan.put(script, (COUNTER / ("counter." + lang)).read_text())
    for page, layout in zip(
        pages, ["dashboard" if style == "analysis" else style, "settings"]
    ):
        title = {
            "settings": "Settings",
            "blank": "New application",
            "dashboard": "Dashboard",
        }[layout]
        content = {
            "settings": 'TextBlock { Text: "Profile name"; }\n        TextBox User { Text: "Guest"; Height: 40; Background: "#ffffff"; Foreground: "#192e50"; BorderColor: "#bfd1e6"; }',
            "blank": "",
            "dashboard": """Row { Gap: 12; Height: 48;
            Row { Flex: 1; Background: "#dfeaff"; CornerRadius: 8; Padding: 12;
                TextBlock { Text: "Sessions"; Flex: 1; Foreground: "#284e99"; }
                TextBlock { Text: "24"; FontWeight: 600; FontSize: 18; Foreground: "#173c82"; }
            }
            Row { Flex: 1; Background: "#d8f3ee"; CornerRadius: 8; Padding: 12;
                TextBlock { Text: "Tasks"; Flex: 1; Foreground: "#146459"; }
                TextBlock { Text: "12"; FontWeight: 600; FontSize: 18; Foreground: "#11594f"; }
            }
        }""",
        }[layout]
        action = 'Button Action { CornerRadius: 7; BorderWidth: 0; Background: "#285dc4"; Foreground: "#ffffff"; Height: 40; TextBlock { Text: "Continue"; HorizontalAlignment: "Center"; VerticalAlignment: "Center"; IsHitTestVisible: false; } }'
        profile = {"width": 480, "height": 340}
        if kind != "native":
            profile = json.loads((COUNTER / "Main.preview.json").read_text())
            profile.update(width=480, height=340)
            action = """Row { Gap: 16; Height: 44;
            Button Action { CornerRadius: 7; BorderWidth: 0; Background: "#285dc4"; Foreground: "#ffffff"; Width: 140; on Click { script.increment() } TextBlock { Text: "Increment"; HorizontalAlignment: "Center"; VerticalAlignment: "Center"; Wrap: false; IsHitTestVisible: false; } }
            TextBlock Count { Text: script.count; FontSize: 26; FontWeight: 600; Foreground: "#2256af"; VerticalAlignment: "Center"; }
        }
        TextBlock { Text: script.phase; }
        Button Another { CornerRadius: 7; BorderWidth: 0; Background: "#dce9fb"; Foreground: "#204881"; Height: 40; TextBlock { Text: "New command"; HorizontalAlignment: "Center"; VerticalAlignment: "Center"; IsHitTestVisible: false; } }"""
        plan.put(
            page,
            '''component Main {
    Panel Root {
        Padding: 24; Gap: 12; Flex: 1; Background: "#f3f6fc"; Foreground: "#192e50";
        TextBlock Heading { Text: "'''
            + title
            + """"; FontSize: 24; FontWeight: 600; }
        """
            + content
            + """
        """
            + action
            + """
    }
}
""",
        )
        if compact:
            plan.put("app.json", dump(app))
            return
        plan.put(str(Path(page).with_suffix(".preview.json")), dump(profile))
    plan.put("tests/check.py", (TEMPLATES / "check.py").read_text())
    plan.put(".gitignore", "build-*/\n*.workspace*\n*.lsplugin\n__pycache__/\n")
    if kind == "mixed":
        plan.put(script, (COUNTER / "mixed.lua").read_text())
        if style in ("dashboard", "analysis"):
            plan.put(script, (TEMPLATES / "scope.lua").read_text())
            app["windows"][0].update(
                width=600,
                height=320,
                title="Studio Scope",
                charts={"Chart": "counter.signal"},
            )
            app["script"]["live"] = {"rules": "analysis.lua", "task": "acquisition"}
            files.append("analysis.lua")
            plan.put("analysis.lua", (TEMPLATES / "analysis.lua").read_text())
            plan.put(
                "tests/scope.semantic.json",
                dump(
                    [
                        {"op": "wait", "id": "RunState", "value": "Pause"},
                        {"op": "invoke", "id": "Toggle"},
                        {"op": "wait", "id": "RunState", "value": "Start"},
                        {"op": "invoke", "id": "Toggle"},
                        {"op": "wait", "id": "RunState", "value": "Pause"},
                    ]
                ),
            )
            plan.put(
                "windows-x64.json",
                dump(
                    json.loads((ROOT / "examples/windows-x64.json").read_text())
                    | {"plan": "tests/scope.semantic.json"}
                ),
            )
            layout = (TEMPLATES / "Scope.gui").read_text()
            if style == "analysis":
                layout = layout.replace("Signal monitor", "Batch analysis")
                app["windows"][0]["title"] = "Studio Analysis"
                plan.put("analysis.lua", (TEMPLATES / "batch.lua").read_text())
            plan.put("Main.gui", layout)
            plan.put(
                "Main.preview.json",
                dump(
                    dict(
                        width=600,
                        height=320,
                        sample={},
                        resources={
                            "script.stats": "Sample    32 points",
                            "script.action": "Start",
                        },
                        bindings=dict(
                            fields={
                                "script.stats": {"type": "string"},
                                "script.action": {"type": "string"},
                            },
                            commands={"toggle": []},
                        ),
                    )
                ),
            )
            plan.put(
                "Settings.gui",
                plan.after["Main.gui"].replace("Signal monitor", "Sample settings"),
            )
            plan.put("Settings.preview.json", plan.after["Main.preview.json"])
        native(plan, app, files)
    plan.put("app.json", dump(app))
    plan.put("assets.json", dump({"files": [dict(path=f, source=f) for f in files]}))
    plan.put(CONFIG, dump(cfg))


def native(plan, app, files):
    if (
        "module" in app
        or MODULE in files
        or "counter.math" in app["script"].get("services", [])
        or plan.read(MODULE) is not None
    ):
        raise ValueError("已有同名模块、资源或服务")
    plan.put("native/CMakeLists.txt", (TEMPLATES / "project.cmake").read_text(), True)
    plan.put("native/samples.hpp", (COUNTER / "samples.hpp").read_text(), True)
    plan.put("native/service.cpp", (COUNTER / "increment.cpp").read_text(), True)
    app["module"] = {"file": MODULE}
    app["script"].setdefault("services", []).append("counter.math")
    files.append(MODULE)


def change(plan, op, args, page=None):
    if op == "new":
        new(plan, *args)
    elif op == "model":
        kind, key, value = args
        profile = Path(page or "Main.gui").with_suffix(".preview.json").as_posix()
        cfg = json.loads(plan.read(profile) or "{}")
        schema = cfg.setdefault("bindings", {})
        fields = schema.setdefault("fields", {})
        commands = schema.setdefault("commands", {})
        name = key.strip().removeprefix("script.")
        identifier(name)
        path = "script." + name
        if kind == "action":
            args = [v.strip() for v in value.split(",")] if value.strip() else []
            if not all(v in ("string", "bool", "number") for v in args):
                raise ValueError(
                    "参数类型可选 string、number、bool，多个参数用逗号分隔"
                )
            commands[name] = args
        elif kind == "remove-action":
            del commands[name]
        elif kind == "remove-field":
            del fields[path]
            cfg.get("resources", {}).pop(path, None)
        elif kind in ("string", "number", "bool"):
            sample = value if kind == "string" else json.loads(value)
            if (kind == "number" and type(sample) not in (int, float)) or (
                kind == "bool" and type(sample) != bool
            ):
                raise ValueError("样本类型不匹配")
            json.dumps(sample, allow_nan=False)
            fields.setdefault(path, {})["type"] = kind
            cfg.setdefault("resources", {})[path] = sample
        else:
            raise ValueError("未知模型操作")
        for key, spec in fields.items():
            if "setter" in spec and (
                spec["type"] != "string" or commands.get(spec["setter"]) != ["string"]
            ):
                raise ValueError(key + " 的写回需要单个字符串参数")
        plan.put(profile, dump(cfg))
    elif op == "sample":
        (source,) = args
        profile = Path(page or "Main.gui").with_suffix(".preview.json").as_posix()
        cfg = json.loads(plan.read(profile) or "{}")
        with Path(source).open(encoding="utf-8-sig", newline="") as stream:
            if Path(source).suffix.lower() == ".csv":
                items = list(csv.DictReader(stream, strict=True))
            else:
                items = json.load(stream)
        if not isinstance(items, list) or any(
            not isinstance(row, dict)
            or set(row) != {"key", "title"}
            or not isinstance(row["key"], str)
            or not row["key"]
            or not isinstance(row["title"], str)
            for row in items
        ):
            raise ValueError("需要 key、title 字符串列")
        if len({row["key"] for row in items}) != len(items):
            raise ValueError("样本 key 重复")
        cfg.setdefault("sample", {})["items"] = items
        plan.put(profile, dump(cfg))
    elif op == "split-balance":
        app = json.loads(plan.read("app.json"))
        entry = app["script"]["entry"]
        source = plan.read(entry)
        call = "net = await self.balance(amounts)"
        if (
            entry != "books.py"
            or "from .rules import" not in source
            or source.count(PYTHON_BALANCE) != 1
            or source.count(call) != 1
        ):
            raise ValueError("请使用 Python 账本的默认结余方法")
        manifest = assets(plan)
        if any(r["path"] == "balance.py" for r in manifest["files"]):
            raise ValueError("已登记 balance.py")
        plan.put("balance.py", balance_module(PYTHON_BALANCE), create=True)
        app["script"]["live"]["modules"] = ["balance.py"]
        plan.put("app.json", dump(app))
        # Keep a per-instance function. Candidate code runs in an isolated namespace
        # and is only installed after both contracts and the current record pass.
        changes = (
            (PYTHON_BALANCE, ""),
            (call, "net = await self.calculate(self, amounts)"),
            ("from .rules import", "from .balance import balance\nfrom .rules import"),
            (
                "self.validate = validated",
                "self.calculate = balance\n        self.validate = validated",
            ),
            (
                "def reload_rules(self, source: str):",
                """def reload_rules(self, source: str, calculation: str):
        import inspect

        module = {}
        exec(compile(calculation, "balance.py", "exec"), module)
        calculate = module["balance"]
        if not inspect.iscoroutinefunction(calculate):
            raise ValueError("balance.py 需要异步 balance(model, amounts)")
        inspect.signature(calculate).bind(self, [])""",
            ),
            (
                "self.validate, self.totals = candidate",
                "self.calculate = calculate\n        self.validate, self.totals = candidate",
            ),
        )
        for before, after in changes:
            if source.count(before) != 1:
                raise ValueError("请使用 Python 账本的默认规则入口")
            source = source.replace(before, after)
        plan.put(entry, source)
        manifest["files"].append(dict(path="balance.py", source="balance.py"))
        plan.put("assets.json", dump(manifest))
    elif op == "split-rules":
        app = json.loads(plan.read("app.json"))
        entry = app["script"]["entry"]
        source = plan.read(entry)
        lang = Path(entry).suffix
        if lang == ".py":
            old, replacement = "self.count += 1", "self.count = increment(self.count)"
            header = "from .rules import increment"
            rules = "from .step import STEP\n\ndef increment(value):\n    return value + STEP\n"
            step = "STEP = 1\n"
        elif lang == ".lua":
            old, replacement = (
                "self.count = self.count + 1",
                "self.count = increment(self.count)",
            )
            header = 'local increment = require("rules")'
            rules = 'local step = require("step")\nreturn function(value) return value + step end\n'
            step = "return 1\n"
        else:
            raise ValueError("只支持 Python 和 Lua 计数器")
        if source != (COUNTER / ("counter" + lang)).read_text():
            raise ValueError("请使用未修改的空白模板计数器，避免覆盖现有业务代码")
        manifest = assets(plan)
        plan.put(entry, header + "\n" + source.replace(old, replacement))
        for name, body in (("rules", rules), ("step", step)):
            path = name + lang
            plan.put(path, body, create=True)
            manifest["files"].append(dict(path=path, source=path))
        plan.put("assets.json", dump(manifest))
        if not plan.read(CONFIG):
            plan.put(
                CONFIG,
                dump(settings("python" if lang == ".py" else "lua", ["Main.gui"])),
            )
    elif op == "add-native":
        app = json.loads(plan.read("app.json"))
        data = assets(plan)
        files = [r["path"] for r in data["files"]]
        native(plan, app, files)
        if app["script"]["entry"] == "books.py" and app["script"].get("live"):
            model = plan.read("books.py")
            if model.count(PYTHON_BALANCE) == 1:
                plan.put("books.py", model.replace(PYTHON_BALANCE, NATIVE_BALANCE))
            elif (
                "balance.py" in files
                and "from .balance import balance" in model
                and plan.read("balance.py") == balance_module(PYTHON_BALANCE)
            ):
                plan.put("balance.py", balance_module(NATIVE_BALANCE))
        data["files"].append(dict(path=MODULE, source=MODULE))
        plan.put("app.json", dump(app))
        plan.put("assets.json", dump(data))
        cfg = (
            load(plan)
            if plan.read(CONFIG)
            else settings("mixed", [w["page"] for w in app["windows"]])
        )
        cfg["kind"] = "mixed"
        plan.put(CONFIG, dump(cfg))
    elif op == "migrate":
        app = json.loads(plan.read("app.json"))
        cfg = json.loads(plan.read(CONFIG) or '{"version":0}')
        if cfg["version"] != 0:
            raise ValueError("只接受版本 0 或未创建 studio.json 的工程")
        if "script" not in app:
            kind = "native"
        elif "module" in app:
            kind = "mixed"
        else:
            kind = "lua" if app["script"]["entry"].endswith(".lua") else "python"
        cfg.pop("version")
        pages = [w["page"] for w in app["windows"]]
        manifest = assets(plan)
        if not plan.read("assets.json"):
            plan.put("assets.json", dump(manifest))
            if not plan.read("Main.preview.json"):
                plan.put("Main.preview.json", dump(preview(plan)))
        for asset in manifest["files"]:
            name = asset["path"]
            if (
                name.endswith(".gui")
                and name not in pages
                and plan.read(str(Path(name).with_suffix(".preview.json")))
            ):
                pages.append(name)
        plan.put(CONFIG, dump(settings(kind, pages) | cfg))
    elif op in ("include", "exclude"):
        cfg = load(plan)
        (name,) = args
        path = local(plan.root, name)
        name = path.relative_to(plan.root).as_posix()
        manifest = assets(plan)
        rows = manifest["files"]
        if op == "include":
            if not path.is_file() or any(
                r["path"].casefold() == name.casefold() for r in rows
            ):
                raise ValueError("文件缺失或已经包含 " + name)
            if name in (CONFIG, "assets.json", "windows-x64.json") or name.startswith(
                "build-"
            ):
                raise ValueError("工程配置和构建目录不属于应用资源")
            rows.append(dict(path=name, source=name))
            if name.endswith(".gui") and name not in cfg["pages"]:
                cfg["pages"].append(name)
        else:
            row = next((r for r in rows if r["path"] == name), None)
            if not row:
                raise ValueError("未包含 " + name)
            app = json.loads(plan.read("app.json"))
            if name in required_files(app, cfg) or name == cfg["page"]:
                raise ValueError("入口或运行依赖不可移除 " + name)
            rows.remove(row)
            if name in cfg["pages"]:
                cfg["pages"].remove(name)
        plan.put("assets.json", dump(manifest))
        plan.put(CONFIG, dump(cfg))
    elif op == "select":
        cfg = load(plan)
        key, value = args
        if key not in (
            "page",
            "configuration",
            "sdk",
            "toolchain",
            "host",
            "preview_host",
            "target",
        ):
            raise ValueError(key)
        if key == "page" and value not in cfg["pages"]:
            raise ValueError(value)
        if key == "toolchain":
            value = "" if value == "default" else Path(value).resolve().as_posix()
        if key == "configuration" and value not in ("Debug", "Release"):
            raise ValueError(value)
        if key == "target" and value not in ("application", "preview", "design"):
            raise ValueError(value)
        cfg[key] = value
        plan.put(CONFIG, dump(cfg))
    else:
        edit(plan, op, args, page or "Main.gui")
    return plan


def remember(root):
    file = STATE / "recent.json"
    recent = json.loads(file.read_text()) if file.exists() else []
    atomic(file, dump([str(root)] + [r for r in recent if r != str(root)][:11]))


def required_files(app, cfg):
    script = app.get("script", {})
    required = {"app.json", *(w["page"] for w in app["windows"])}
    if len(app["windows"]) == 1:
        required.add(cfg["page"])
    for name in (
        app.get("assembly"),
        script.get("entry"),
        script.get("live", {}).get("rules"),
        app.get("module", {}).get("file"),
    ):
        if name:
            required.add(name)
    return required


def manifest_errors(root, cfg, app, rows):
    errors = []
    keys = set()
    for row in rows:
        key = row["path"]
        local(root, key)
        if key.casefold() in keys:
            errors.append("重复资源 " + key)
        keys.add(key.casefold())
        if key != MODULE and not local(root, row["source"]).is_file():
            errors.append("assets.json 缺少 " + row["source"])
    for missing in sorted(required_files(app, cfg) - {r["path"] for r in rows}):
        errors.append("资源清单缺少 " + missing)
    if ("module" in app) != (cfg["kind"] == "mixed"):
        errors.append("项目类型与应用模块不一致")
    if cfg["kind"] == "mixed" and app.get("module", {}).get("file") != MODULE:
        errors.append("应用模块版本不一致")
    if cfg["kind"] == "mixed" and set(app["script"].get("services", [])) != {
        "counter.math"
    }:
        errors.append("服务依赖与 counter.math 模块不符")
    return errors


def check(plan, cfg):
    root = plan.root
    host = Path(cfg["host"] or HOST)
    app = json.loads(plan.read("app.json"))
    errors = manifest_errors(root, cfg, app, assets(plan)["files"])
    if cfg["kind"] != "native":
        if not host.is_file() or not os.access(host, os.X_OK):
            errors.append(f"studio.json host 不可执行 {host}")
        script = app["script"]["entry"]
        backend = "python" if script.endswith(".py") else "lua"
        if len(list(host.parent.glob(f"libsimple.script.{backend}-*.lsplugin"))) != 1:
            errors.append(
                f"{host.parent} 需要唯一的 {backend} 后端，请启用 LIBSIMPLE_BUILD_SCRIPT_{backend.upper()}"
            )
        if not plan.read(script):
            errors.append(f"app.json script.entry 缺少 {script}")
    if cfg["kind"] in ("mixed", "native"):
        if not (root / "native/CMakeLists.txt").is_file():
            errors.append("缺少 native/CMakeLists.txt")
        for tool in ("cmake", "ninja"):
            if not shutil.which(tool):
                errors.append("缺少 " + tool)
        if cfg.get("toolchain") and not Path(cfg["toolchain"]).is_file():
            errors.append("找不到 CMake 工具链 " + cfg["toolchain"])
        sdk = (
            BUILD / "StudioSource.cmake"
            if cfg["sdk"] == "source"
            else Path(sdk_directory(cfg)) / "libsimpleConfig.cmake"
        )
        if not sdk.is_file():
            errors.append("studio.json sdk 路径无效 " + str(sdk))
        elif INSTALLED:
            runtime = sdk.resolve().parents[3] / "bin/native_gui.dll"
            if not runtime.is_file() or not filecmp.cmp(
                runtime, BUILD / "native_gui.dll", shallow=False
            ):
                errors.append(
                    f"SDK 与工作台的 native_gui.dll 不匹配，请使用同批 SDK：{runtime}"
                )
    if cfg["preview_host"] and not Path(cfg["preview_host"]).is_file():
        errors.append("preview_host 不存在")
    if errors:
        raise ValueError("\n".join(errors))
    return host


def build_location(text, files):
    for line in text.splitlines():
        match = re.search(
            r"(native/.+?)(?:\((\d+)(?:,\d+)?\)|:(\d+)(?::\d+)?):?\s*(?:fatal )?error",
            line,
            re.I,
        )
        if match and match[1] in files:
            return line, (match[1], int(match[2] or match[3]), 1)


def build(root, cfg, diagnostics=False):
    out = root / ("build-" + cfg["configuration"])
    if cfg["kind"] not in ("native", "mixed"):
        return None
    sdk = sdk_directory(cfg)
    toolchain = cfg.get("toolchain", "")
    cache = out / "CMakeCache.txt"
    reset = []
    if cache.exists():
        previous = re.search(
            r"^CMAKE_TOOLCHAIN_FILE:\w+=(.*)$", cache.read_text(), re.MULTILINE
        )
        if (previous[1] if previous else "") != toolchain:
            reset = ["--fresh"]
    sp.run(
        [
            "cmake",
            "-S",
            root / "native",
            "-B",
            out,
            "-G",
            "Ninja",
            *reset,
            "-DCMAKE_TOOLCHAIN_FILE=" + toolchain,
            "-DCMAKE_BUILD_TYPE=" + cfg["configuration"],
            "-DSTUDIO_SOURCE_TARGETS="
            + (str(BUILD / "StudioSource.cmake") if sdk == "source" else ""),
            "-Dlibsimple_DIR=" + sdk if sdk != "source" else "-Ulibsimple_DIR",
        ],
        check=True,
    )
    command = ["cmake", "--build", out, "--target", "application"]
    if diagnostics:
        result = sp.run(
            command,
            stdout=sp.PIPE,
            stderr=sp.STDOUT,
            env=dict(os.environ, VSLANG="1033"),
        )
        text = (
            result.stdout.decode(errors="replace")
            .replace("\\", "/")
            .replace(root.as_posix() + "/", "")
        )
        if result.returncode:
            match = build_location(
                text,
                {
                    file.relative_to(root).as_posix()
                    for file in (root / "native").rglob("*")
                    if file.is_file()
                },
            )
            if match:
                message, (name, line, _) = match
                raise ValueError(
                    "STUDIO_BUILD " + json.dumps([name, line, message]) + " END_BUILD"
                )
            raise ValueError(text[-3500:])
        print(text[-3500:])
    else:
        sp.run(command, check=True)
    executable = "application.exe" if os.name == "nt" else "application"
    return out / (executable if cfg["kind"] == "native" else MODULE)


def run_child(cmd, root):
    with sp.Popen(cmd, cwd=root) as child:

        def stop(*unused):
            child.terminate()

        previous = signal.signal(signal.SIGTERM, stop)
        try:
            return child.wait()
        finally:
            signal.signal(signal.SIGTERM, previous)


def launch(plan, op, frames=0, diagnostics=False, observe="", inspect_control=""):
    root = plan.root
    cfg = load(plan)
    page = cfg["page"]
    debugger = []
    if op == "debug-native":
        debugger = json.loads(os.environ.get("STUDIO_NATIVE_DEBUGGER", "[]"))
        if (
            not isinstance(debugger, list)
            or not debugger
            or not all(isinstance(arg, str) for arg in debugger)
            or not Path(debugger[0]).is_absolute()
            or not Path(debugger[0]).is_file()
        ):
            raise ValueError(
                "请将 STUDIO_NATIVE_DEBUGGER 设为调试器绝对路径及前置参数的 JSON 数组"
            )
    if op == "run":
        op = cfg["target"]
    if op in ("design", "preview"):
        suffix = (
            hashlib.sha256(cfg["preview_host"].encode()).hexdigest()[:12]
            if cfg["preview_host"]
            else ""
        )
        workspace = root / (page + ".workspace" + suffix)
        args = [
            BUILD / "simple-studio",
            "--project",
            root,
            "--entry",
            page,
            "--workspace",
            workspace,
        ]
        if cfg["preview_host"]:
            args += ["--preview-host", cfg["preview_host"]]
        if workspace.exists():
            args = [BUILD / "simple-studio", "--workspace", workspace]
        if op == "preview":
            args += ["--auto-preview"]
        remember(root)
        if plan.read("assets.json") or plan.read("Main.preview.json"):
            return run_child(args, root)
        profile = Plan(root)
        profile.put("Main.preview.json", dump(preview(plan)), create=True)
        undo = profile.apply()
        try:
            return run_child(args, root)
        finally:
            if Plan(root).read("Main.preview.json") == undo.before["Main.preview.json"]:
                undo.apply()
    host = check(plan, cfg)
    if op == "check":
        return 0
    binary = build(root, cfg, diagnostics and op == "build")
    if op == "build":
        return 0
    remember(root)
    if cfg["kind"] == "native":
        if op == "diagnose":
            raise ValueError("原生工程请使用外部调试器")
        return run_child([*debugger, binary, root / page], root)
    # Never overwrite app.json or copy the native binary into the user's sources.
    with tempfile.TemporaryDirectory(prefix="studio-run-") as directory:
        dest = Path(directory)
        manifest = assets(plan)
        app = json.loads(plan.read("app.json"))
        # In multi-window applications the design selection may be a child dialog.
        if len(app["windows"]) == 1:
            app["windows"][0]["page"] = page
        for row in manifest["files"]:
            name = row["source"]
            target = local(dest, name)
            target.parent.mkdir(parents=True, exist_ok=True)
            if row["path"] == "app.json":
                target.write_text(dump(app))
            else:
                shutil.copyfile(
                    binary if row["path"] == MODULE else local(root, name), target
                )
        (dest / "assets.json").write_text(dump(manifest))
        cmd = [*debugger, host, dest, *HOST_OPTIONS]
        if diagnostics:
            cmd.append("--diagnostics")
            if inspect_control:
                cmd += ["--inspect-control", inspect_control]
            if observe:
                cmd += ["--observe", observe]
        if frames:
            cmd += ["--frames", str(frames)]
        if op == "diagnose":
            from diagnostics import Diagnostics

            trace = Diagnostics(root)
            result = sp.run(cmd, cwd=root, capture_output=True, timeout=30)
            trace.feed(result.stdout, True)
            if result.returncode:
                if not trace.location:
                    trace.error = result.stderr.decode(errors="replace").strip()
                    for name, number in re.findall(
                        r"application:([-\w./]+\.(?:lua|py|gui)):(\d+)", trace.error
                    ):
                        trace.position("exception", name, int(number))
                if trace.location:
                    print(
                        "STUDIO_BUILD "
                        + json.dumps([*trace.location, trace.error])
                        + " END_BUILD",
                        file=sys.stderr,
                    )
                else:
                    print(
                        result.stderr.decode(errors="replace")
                        or trace.render(result.returncode),
                        file=sys.stderr,
                    )
            else:
                print(trace.render(0))
            return result.returncode
        return run_child(cmd, root)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wait-for-job", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--button", default="")
    parser.add_argument(
        "operation",
        choices=[
            "diagnose",
            "debug-native",
            "center",
            "assistant",
            "pack",
            "new",
            "wizard",
            "recent",
            "select",
            "include",
            "exclude",
            "check",
            "build",
            "run",
            "design",
            "preview",
            "add-native",
            "split-rules",
            "split-balance",
            "migrate",
            "event",
            "rename",
            "import",
            "references",
            "search",
            "search-regex",
            "replace-regex",
            "replace",
            "model",
            "sample",
            "format",
            "fix",
            "undo",
        ],
    )
    parser.add_argument("root", nargs="?", default=".")
    parser.add_argument("args", nargs="*")
    parser.add_argument("--page", default="")
    parser.add_argument("--diagnostics", action="store_true")
    parser.add_argument("--observe", default="")
    parser.add_argument("--inspect-control", default="")
    parser.add_argument("--frames", type=int, default=0)
    parser.add_argument("--apply", action="store_true")
    a = parser.parse_args()
    if a.wait_for_job and sys.stdin.buffer.read(1) != b"1":
        return 1
    plan = Plan(a.root)
    op = a.operation
    if op == "pack":
        import release_panel
        import time

        os.environ.setdefault("STUDIO_PYTHON_HOME", sys.base_prefix)
        os.environ["STUDIO_PYTHON"] = sys.executable
        job = release_panel.Release(plan.root, "pack")
        while not job.done():
            time.sleep(0.1)
        status, report = job.result()
        if not job.succeeded:
            raise ValueError(status + " " + report)
        print(status, job.folder)
        return
    if op == "assistant":
        from studio_agent import run

        return run(plan.root, a.page)
    if op == "center":
        env = dict(
            os.environ,
            STUDIO_PYTHON=sys.executable,
            STUDIO_ROOT=str(plan.root),
            STUDIO_PAGE=a.page,
            STUDIO_BUTTON=a.button,
            STUDIO_OBSERVE=a.observe,
            STUDIO_TOOLS=str(ROOT / "tools"),
        )
        if INSTALLED:
            env["PYTHONHOME"] = str(ROOT)
        return sp.call(
            [HOST, ROOT / "ui/project", *HOST_OPTIONS],
            env=env,
        )
    if op == "recent":
        print(
            (STATE / "recent.json").read_text()
            if (STATE / "recent.json").exists()
            else "[]"
        )
        return
    if op == "diagnose":
        return launch(plan, op, 2, True, a.observe, a.inspect_control)
    if op in ("run", "design", "preview", "check", "build", "debug-native"):
        return launch(plan, op, a.frames, a.diagnostics, a.observe, a.inspect_control)
    if op in ("search", "search-regex", "references"):
        pages = pages_of(plan)
        if op != "references":
            pattern = re.compile(
                a.args[0] if op == "search-regex" else re.escape(a.args[0])
            )
            for path, text in pages.items():
                for line, s in enumerate(text.splitlines(), 1):
                    if pattern.search(s):
                        print(f"{path}:{line}  {s.strip()}")
        else:
            for path, start, end in references(parse(pages), a.args[0]):
                print(path, pages[path].encode()[:start].count(b"\n") + 1, start, end)
        return
    history = STATE / "undo.json"
    if op == "undo":
        data = json.loads(history.read_text())
        if data["root"] != str(plan.root):
            raise ValueError("撤销记录不属于当前项目")
        plan.before, plan.after = data["before"], data["after"]
    elif op == "wizard":
        kind = input("1/3  python / lua / mixed / native [python]  ") or "python"
        style = input("2/3  " + " / ".join(STYLES) + " [blank]  ") or "blank"
        if kind not in KINDS or style not in STYLES:
            raise ValueError("模板无效")
        new(plan, kind, style)
    else:
        if op == "new" and (
            len(a.args) != 2 or a.args[0] not in KINDS or a.args[1] not in STYLES
        ):
            raise ValueError("new DIR python|lua|native|mixed " + "|".join(STYLES))
        change(plan, op, a.args, a.page)
    print("".join(plan.diff()))
    if not plan.after:
        return
    if op == "wizard":
        a.apply = input("3/3  写入以上文件？[y/N] ") == "y"
    if a.apply:
        undo = plan.apply()
        atomic(
            history,
            dump({"root": str(plan.root), "before": undo.before, "after": undo.after}),
        )
        remember(plan.root)
        if plan.jump:
            print(*plan.jump)
    else:
        print("预览，未写入。使用 --apply 执行。")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (
        ValueError,
        csv.Error,
        re.error,
        KeyError,
        TypeError,
        OSError,
        sp.CalledProcessError,
        SyntaxError,
        IndexError,
    ) as error:
        sys.exit(str(error))
