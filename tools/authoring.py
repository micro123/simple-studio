"""Versioned edits for Studio projects. No business module imports."""

import ast
import difflib
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INSTALLED = (ROOT / "simple-studio.exe").is_file()
BUILD = (
    ROOT
    if INSTALLED or (ROOT / "simple-studio").is_file()
    else Path(os.environ.get("STUDIO_BUILD", ROOT / "build")).resolve()
)
AGENT_APP = BUILD / ("simple-agent" if os.name == "nt" else "simple-agent.d") / "app"
if INSTALLED:
    os.environ.update(
        STUDIO_BUILD=str(ROOT), STUDIO_PYTHON_HOME=str(ROOT), PYTHONUTF8="1"
    )
    os.environ["PATH"] = os.pathsep.join(
        filter(None, (str(ROOT), os.environ.get("PATH")))
    )
STATE = (
    Path(os.environ.get("XDG_STATE_HOME", Path.home() / ".local/state"))
    / "simple-studio"
)


def dump(value):
    return json.dumps(value, ensure_ascii=False, indent=2) + "\n"


def local(root, name):
    file = root / name
    if (
        not name
        or file == root
        or file.resolve() != file
        or not file.is_relative_to(root)
    ):
        raise ValueError(f"需要项目内的普通路径 {name}")
    return file


def atomic(file, data):
    file.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=file.parent, delete=False) as out:
        tmp = Path(out.name)
        out.write(data.encode())
    try:
        if file.exists():
            tmp.chmod(file.stat().st_mode & 0o777)
        tmp.replace(file)
    finally:
        tmp.unlink(missing_ok=True)


class Plan:
    def __init__(self, root):
        self.root = Path(root).resolve()
        self.before = {}
        self.after = {}
        self.jump = None

    def read(self, name):
        if name not in self.before:
            file = local(self.root, name)
            self.before[name] = file.read_bytes().decode() if file.exists() else None
        return self.before[name]

    def put(self, name, data, create=False):
        old = self.read(name)
        if create and old is not None:
            raise ValueError(f"已有文件 {name}")
        if old != data:
            self.after[name] = data

    def diff(self):
        for name, data in self.after.items():
            for line in difflib.unified_diff(
                (self.before[name] or "").splitlines(True),
                (data or "").splitlines(True),
                name,
                name,
            ):
                yield line if line.endswith("\n") else line + "\n\\ 文件末尾无换行\n"

    def apply(self, publisher=None):
        for name, text in self.before.items():
            file = local(self.root, name)
            if (file.read_bytes().decode() if file.exists() else None) != text:
                raise ValueError(f"文件版本冲突 {name}")

        def matches(file, value):
            return (file.read_bytes().decode() if file.exists() else None) == value

        done = []
        try:
            for name, value in self.after.items():
                file = local(self.root, name)
                if not matches(file, self.before[name]):
                    raise ValueError(f"文件版本冲突 {name}")
                if publisher:
                    report = publisher(file, self.before[name], value)
                    if report.get("published"):
                        done.append(name)
                    if report.get("error") or not report.get("verified"):
                        raise ValueError(
                            f"{name} 发布={report.get('published', False)} 核对={report.get('verified', False)}："
                            + report.get("error", "结果未确认")
                        )
                elif value is None:
                    file.unlink()
                else:
                    atomic(file, value)
                if name not in done:
                    done.append(name)
                if not matches(file, value):
                    raise ValueError(f"写入后未能核实 {name}")
        except (OSError, ValueError) as error:
            uncertain = []
            for name in reversed(done):
                try:
                    file = local(self.root, name)
                    if not matches(file, self.after[name]):
                        uncertain.append(name)
                        continue
                    if publisher:
                        report = publisher(file, self.after[name], self.before[name])
                        if report.get("error") or not report.get("verified"):
                            uncertain.append(name)
                            continue
                    elif self.before[name] is None:
                        file.unlink()
                    else:
                        atomic(file, self.before[name])
                    if not matches(file, self.before[name]):
                        uncertain.append(name)
                except (OSError, ValueError):
                    uncertain.append(name)
            if uncertain:
                raise ValueError(
                    "部分文件发生外部修改或无法核实，请重新读取，未自动重试："
                    + ", ".join(uncertain)
                ) from error
            raise
        undo = Plan(self.root)
        undo.before = self.before | self.after
        undo.after = {name: self.before[name] for name in self.after}
        return undo


def parse(pages, **options):
    proc = subprocess.run(
        [BUILD / "studio-author"],
        input=dump(dict(pages=pages, **options)),
        text=True,
        capture_output=True,
    )
    if proc.returncode:
        raise ValueError(proc.stderr.strip())
    return json.loads(proc.stdout)


def identifier(name):
    if not re.fullmatch(r"[a-zA-Z_][a-zA-Z_0-9]*", name):
        raise ValueError("无效名称 " + name)


def splice(text, ranges):
    raw = text.encode()
    for start, end, value in sorted(ranges, reverse=True):
        raw = raw[:start] + value.encode() + raw[end:]
    return raw.decode()


def format_page(text, tokens):
    # Reindent only line-leading whitespace. Preserve token contents and line endings.
    raw = text.encode()
    depth = 0
    last = -1
    edits = []
    for start, end, kind in tokens:
        token = raw[start:end]
        line = raw.rfind(b"\n", 0, start) + 1
        if token == b"}":
            depth -= 1
        if line > last and not raw[line:start].strip():
            edits.append((line, start, "    " * depth))
        if token == b"{":
            depth += 1
        last = end - 1
    return splice(text, edits)


def gui_files(root):
    for file in sorted(root.rglob("*.gui")):
        rel = file.relative_to(root)
        if not any(d.startswith((".", "build")) for d in rel.parts[:-1]):
            yield rel


def pages_of(plan):
    pages = {str(rel): plan.read(str(rel)) for rel in gui_files(plan.root)}
    if not pages:
        raise ValueError("没有 .gui 页面")
    return pages


def imported_pages(data, path):
    page = data[path]
    if page["missing"]:
        raise ValueError("缺少导入 " + page["missing"][0])
    return set(page["visible"])


def references(data, name):
    definitions = [
        (path, start, end)
        for path, page in data.items()
        for n, start, end in page["definitions"]
        if n == name
    ]
    if len(definitions) != 1:
        raise ValueError("需要唯一组件定义 " + name)
    found = definitions.copy()
    for path, page in data.items():
        if definitions[0][0] in imported_pages(data, path):
            found.extend((path, a, b) for n, a, b, _ in page["references"] if n == name)
    return found


def script_method(text, lang, name):
    identifier(name)
    if lang == ".py":
        tree = ast.parse(text)
        classes = [c for c in tree.body if isinstance(c, ast.ClassDef)]
        if len(classes) != 1:
            raise ValueError("需要唯一服务类")
        service = classes[0]
        if any(getattr(item, "name", None) == name for item in service.body):
            raise ValueError("已有方法 " + name)
        if any(
            isinstance(base, ast.Name) and base.id == "Model" for base in service.bases
        ):
            if any(
                isinstance(node, ast.Name)
                and node.id == name
                and isinstance(node.ctx, ast.Store)
                for node in ast.walk(service)
            ):
                raise ValueError("已有同名字段 " + name)
            lines = text.splitlines(True)
            at = sum(map(len, lines[: service.end_lineno]))
            body = f"\n    @action\n    def {name}(self):\n        pass\n"
            text = text[:at] + body + text[at:]
            ast.parse(text)
            return text, at + body.index("pass")
        descriptor = next(
            (
                s.value
                for s in tree.body
                if isinstance(s, ast.Assign)
                and isinstance(s.targets[0], ast.Name)
                and s.targets[0].id == "descriptor"
            ),
            None,
        )
        if not isinstance(descriptor, ast.Dict):
            raise ValueError("需要静态 descriptor")
        methods = next(
            (
                val
                for key, val in zip(descriptor.keys, descriptor.values)
                if getattr(key, "value", None) == "methods"
            ),
            None,
        )
        if not isinstance(methods, ast.List):
            raise ValueError("需要静态 methods 列表")
        if any(row.get("name") == name for row in ast.literal_eval(methods)):
            raise ValueError("已有命令 " + name)
        lines = text.encode().splitlines(True)
        index = sum(map(len, lines[: methods.lineno - 1])) + methods.col_offset + 1
        at = sum(map(len, lines[: service.end_lineno]))
        entry = json.dumps(dict(name=name, callback=name, result="void")) + ", "
        body = f"\n    def {name}(self):\n        pass\n"
        text = splice(text, [(index, index, entry), (at, at, body)])
        ast.parse(text)
        return text, text.index("        pass", text.index("def " + name + "(")) + 8
    if lang != ".lua":
        raise ValueError("需要 Python 或 Lua 模块")
    if re.search(r"\b" + name + r"\b", text):
        raise ValueError("已有同名标识符 " + name)
    model = re.search(r"(?m)^local\s+(\w+)\s*=\s*simple\.model\s*\{", text)
    if model:
        target = model.group(1)
        end = re.search(r"(?m)^return\s+" + target + r"\s*\Z", text)
        if not end:
            raise ValueError("需要返回模型 " + target)
        body = f"function {target}.actions:{name}()\n  -- TODO\nend\n\n"
        at = end.start()
        return text[:at] + body + text[at:], at + body.index("-- TODO")
    methods = list(re.finditer(r"(?m)^\s*methods\s*=\s*\{", text))
    end = list(re.finditer(r"(?m)^ +return self\s*$", text))
    if len(methods) != 1 or len(end) != 1:
        raise ValueError("需要模板的 methods 和 return self")
    at = end[0].start()
    text = (
        text[:at] + f"    function self:{name}()\n      -- TODO\n    end\n" + text[at:]
    )
    at = methods[0].end()
    text = text[:at] + f'{{name = "{name}", callback = "{name}"}}, ' + text[at:]
    return text, text.index("-- TODO", text.index("function self:" + name + "("))


def edit(plan, op, args, page):
    pages = pages_of(plan)
    page = str(Path(page))
    if op == "event":
        button, name = args
        app = json.loads(plan.read("app.json"))
        entry = app["script"]["entry"]
        text, jump = script_method(plan.read(entry), Path(entry).suffix, name)
        preview = str(Path(page).with_suffix(".preview.json"))
        profile = json.loads(plan.read(preview) or "{}")
        commands = profile.setdefault("bindings", {}).setdefault("commands", {})
        if name in commands:
            raise ValueError("描述中已有命令 " + name)
        commands[name] = []
        if plan.read(preview) or plan.read("assets.json"):
            plan.put(preview, dump(profile))
        plan.put(entry, text)
        plan.jump = (entry, jump)
        plan.put(
            page,
            parse({page: pages[page]}, page=page, button=button, method=name)[page][
                "changed"
            ],
        )
    elif op == "import":
        (name,) = args
        identifier(name)
        data = parse(pages, rename=name)
        if not any(n == name for n, *_ in data[page]["references"]):
            raise ValueError("当前页未使用组件 " + name)
        owner = references(data, name)[0][0]
        if owner in imported_pages(data, page):
            raise ValueError("当前页已能访问组件 " + name)
        if page in imported_pages(data, owner):
            raise ValueError("不能引入循环导入")
        path = Path(os.path.relpath(owner, Path(page).parent)).as_posix()
        text = pages[page]
        newline = "\r\n" if "\r\n" in text else "\n"
        plan.put(
            page, f"import {json.dumps(path, ensure_ascii=False)};{newline}" + text
        )
    elif op == "rename":
        old, new = args
        identifier(new)
        data = parse(pages, rename=new)
        if any(
            n == new
            for item in data.values()
            for n, *_ in item["definitions"] + item["references"]
        ):
            raise ValueError("名称冲突 " + new)
        ranges = references(data, old)
        for path, text in pages.items():
            plan.put(
                path, splice(text, [(a, b, new) for p, a, b in ranges if p == path])
            )
        if plan.read("app.json"):
            app = json.loads(plan.read("app.json"))
            for window in app["windows"]:
                if window["component"] == old and Path(window["page"]) == Path(
                    ranges[0][0]
                ):
                    window["component"] = new
                    plan.put("app.json", dump(app))
        profile = str(Path(ranges[0][0]).with_suffix(".preview.json"))
        if plan.read(profile):
            cfg = json.loads(plan.read(profile))
            if cfg.get("component") == old:
                cfg["component"] = new
                plan.put(profile, dump(cfg))
    elif op in ("replace", "replace-regex"):
        old, new = args
        if not old:
            raise ValueError("请输入查找内容")
        pattern = re.compile(old, re.MULTILINE) if op == "replace-regex" else None
        for path, text in pages.items():
            plan.put(
                path, pattern.sub(new, text) if pattern else text.replace(old, new)
            )
    else:
        data = parse({page: pages[page]})[page]
        if op == "format":
            plan.put(page, format_page(pages[page], data["tokens"]))
        elif op == "fix":
            if not data["fixes"]:
                raise ValueError("没有可移除的无效字面量")
            _, a, b, _ = data["fixes"][0]
            plan.put(page, splice(pages[page], [(a, b, "")]))
        else:
            raise ValueError(op)
    parse({path: plan.after.get(path, text) for path, text in pages.items()})
