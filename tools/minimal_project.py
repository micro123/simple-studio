"""Static preview of scalar fields and actions in single-page script templates."""

import ast
import json
import re


def preview(plan):
    app = json.loads(plan.read("app.json"))
    (window,) = app["windows"]
    entry = app["script"]["entry"]
    source = plan.read(entry)
    values = {}
    commands = {}
    if entry.endswith(".py"):
        (model,) = [
            c
            for c in ast.parse(source).body
            if isinstance(c, ast.ClassDef)
            and any(isinstance(b, ast.Name) and b.id == "Model" for b in c.bases)
        ]
        for node in model.body:
            if isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name):
                values[node.target.id] = ast.literal_eval(node.value)
            elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)) and any(
                isinstance(d, ast.Name) and d.id == "action"
                for d in node.decorator_list
            ):
                commands[node.name] = [a.arg for a in node.args.args[1:]]
    else:
        model = re.search(r"(?m)^local\s+(\w+)\s*=\s*simple\.model\s*\{", source)
        if not model:
            raise ValueError("需要 simple.model 声明")
        fields = re.compile(
            r'\s*(\w+)\s*=\s*("(?:[^"\\]|\\.)*"|-?\d+(?:\.\d+)?|true|false)\s*([,}])'
        )
        at = model.end()
        while not re.match(r"\s*}", source[at:]):
            match = fields.match(source, at)
            if not match:
                raise ValueError("静态预览只接受标量字面量")
            values[match[1]] = json.loads(match[2])
            at = match.end()
            if match[3] == "}":
                break
        for name, args in re.findall(
            r"(?m)^function\s+" + model[1] + r"\.actions:(\w+)\(([^)]*)\)", source
        ):
            commands[name] = [arg.strip() for arg in args.split(",") if arg.strip()]
    types = {str: "string", int: "number", float: "number", bool: "bool"}
    resources = {"script." + k: v for k, v in values.items() if not k.startswith("_")}
    return dict(
        width=window["width"],
        height=window["height"],
        sample={},
        resources=resources,
        bindings=dict(
            fields={k: dict(type=types[type(v)]) for k, v in resources.items()},
            commands=commands,
        ),
    )
