"""Validate project transactions and persistence with disposable inputs."""

import asyncio
import importlib.util
import os
from pathlib import Path
import shutil
import json
import sys
import subprocess
import tempfile
from types import SimpleNamespace

from model_runtime import simple  # noqa: F401

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from authoring import Plan, ROOT, parse, pages_of, references
import studio_project as projects


def rejected(action):
    try:
        action()
    except ValueError:
        return
    raise AssertionError("expected a conflict")


def author(root):
    page = shutil.copytree(ROOT / "examples/project", root / "rename")
    main = page / "Main.gui"
    main.write_text(
        main.read_text().replace("Project overview", "Heading") + "// Heading\n"
    )
    original = main.read_bytes()
    rejected(lambda: projects.change(Plan(page), "import", ["Heading"]))
    missing = original.split(b"\n", 1)[1]
    main.write_bytes(missing)
    repair = projects.change(Plan(page), "import", ["Heading"])
    revert = repair.apply()
    assert len(references(parse(pages_of(Plan(page))), "Heading")) == 3
    revert.apply()
    assert main.read_bytes() == missing
    main.write_bytes(original)
    refs = references(parse(pages_of(Plan(page))), "Heading")
    assert len(refs) == 3
    rejected(lambda: projects.change(Plan(page), "rename", ["Heading", "Main"]))
    rejected(lambda: projects.change(Plan(page), "rename", ["Heading", "Button"]))
    plan = projects.change(Plan(page), "rename", ["Heading", "Caption"])
    part = page / "Parts.gui"
    previous = part.read_bytes()
    part.write_bytes(previous + b"// external edit\n")
    rejected(plan.apply)
    assert main.read_bytes() == original
    part.write_bytes(previous)
    undo = plan.apply()
    assert (
        main.read_text().count("Caption {") == 2
        and '"Heading"' in main.read_text()
        and "// Heading" in main.read_text()
    )
    undo.apply()
    assert main.read_bytes() == original and part.read_bytes() == previous
    main.write_text(
        'component Main {\nTextBlock { FontSize: "oops"; Text: "ok"; }\n}\n'
    )
    projects.change(Plan(page), "fix", []).apply()
    projects.change(Plan(page), "format", []).apply()
    assert "FontSize" not in main.read_text() and "\n    TextBlock" in main.read_text()
    projects.change(Plan(page), "replace", ["ok", "done"]).apply()
    assert '"done"' in main.read_text()
    before = main.read_bytes()
    undo = projects.change(Plan(page), "replace-regex", ["(don)e", r"\1ation"]).apply()
    assert '"donation"' in main.read_text()
    undo.apply()
    assert main.read_bytes() == before
    sample = root / "rows.csv"
    sample.write_text('key,title\n1,"中文,测试"\n', encoding="utf-8-sig")
    profile = page / "Main.preview.json"
    before = profile.read_bytes() if profile.exists() else None
    undo = projects.change(Plan(page), "sample", [sample]).apply()
    assert json.loads(profile.read_bytes())["sample"]["items"] == [
        dict(key="1", title="中文,测试")
    ]
    undo.apply()
    assert (profile.read_bytes() if profile.exists() else None) == before
    sample = root / "rows.json"
    sample.write_text('[{"key":"1","title":"A"},{"key":"1","title":"B"}]')
    rejected(lambda: projects.change(Plan(page), "sample", [sample]))
    sample.write_text("[]")
    assert projects.change(Plan(page), "sample", [sample]).after


def templates(root):
    for kind in projects.KINDS:
        for layout in projects.STYLES:
            project = root / f"{kind} {layout}"
            if (
                (layout == "ledger" and kind == "native")
                or (layout in projects.SCRIPT_STYLES and kind not in ("python", "lua"))
                or (layout == "analysis" and kind != "mixed")
            ):
                rejected(lambda: projects.change(Plan(project), "new", [kind, layout]))
                assert not project.exists()
                continue
            projects.change(Plan(project), "new", [kind, layout]).apply()
            parse(pages_of(Plan(project)))
            projects.launch(Plan(project), "check")
            rejected(lambda: projects.change(Plan(project), "new", [kind, layout]))
            if layout in projects.SCRIPT_STYLES:
                assert projects.launch(Plan(project), "run", frames=3) == 0
                continue
            if layout == "ledger":
                assert projects.load(Plan(project))["pages"] == [
                    "Main.gui",
                    "Edit.gui",
                    "Confirm.gui",
                ]
                if kind == "python":
                    source = project / "books.py"
                    original = source.read_bytes()
                    undo = projects.change(Plan(project), "add-native", []).apply()
                    assert projects.NATIVE_BALANCE in source.read_text()
                    undo.apply()
                    assert source.read_bytes() == original
                    split = projects.change(Plan(project), "split-balance", []).apply()
                    rejected(
                        lambda: projects.change(Plan(project), "split-balance", [])
                    )
                    module = project / "balance.py"
                    assert module.read_text() == projects.balance_module(
                        projects.PYTHON_BALANCE
                    )
                    native = projects.change(Plan(project), "add-native", []).apply()
                    assert "model.call_service" in module.read_text()
                    native.apply()
                    split.apply()
                    assert source.read_bytes() == original and not module.exists()
                    source.write_text(
                        source.read_text().replace(
                            "return sum(amounts)", "return sum(amounts) + 10"
                        )
                    )
                    assert (
                        "books.py"
                        not in projects.change(Plan(project), "add-native", []).after
                    )
                continue
            if layout == "blank" and kind in ("python", "lua"):
                assert len(list(project.iterdir())) == 3
                assert projects.preview(Plan(project))["resources"]["script.count"] == 0
                assert projects.launch(Plan(project), "run", frames=3) == 0
            if layout == "blank":
                config = project / "studio.json"
                config.write_text(json.dumps(dict(version=0, configuration="Debug")))
                projects.change(Plan(project), "migrate", []).apply()
                assert projects.load(Plan(project))["configuration"] == "Debug"
                rejected(lambda: projects.change(Plan(project), "migrate", []))
            if kind not in ("lua", "python"):
                continue
            page = project / "Main.gui"
            module = next(project.glob("model.*"))
            assert not (project / "simple_model.py").exists()
            originals = (page.read_bytes(), module.read_bytes())
            plan = projects.change(Plan(project), "event", ["Another", "refresh"])
            module.write_bytes(originals[1] + b"\n")
            rejected(plan.apply)
            assert page.read_bytes() == originals[0]
            module.write_bytes(originals[1])
            undo = plan.apply()
            assert (
                "script.refresh()" in page.read_text()
                and (
                    "@action\n    def refresh"
                    if kind == "python"
                    else "Counter.actions:refresh"
                )
                in module.read_text()
            )
            rejected(
                lambda: projects.change(Plan(project), "event", ["Another", "refresh"])
            )
            undo.apply()
            assert (page.read_bytes(), module.read_bytes()) == originals
            projects.change(Plan(project), "add-native", []).apply()
            assert (page.read_bytes(), module.read_bytes()) == originals
            rejected(lambda: projects.change(Plan(project), "add-native", []))
            projects.change(Plan(project), "select", ["configuration", "Debug"]).apply()
            selected = "Main.gui" if layout == "blank" else "Settings.gui"
            projects.change(Plan(project), "select", ["page", selected]).apply()
            cfg = projects.load(Plan(project))
            assert cfg["configuration"] == "Debug" and cfg["page"] == selected
            projects.change(Plan(project), "select", ["host", "/missing/host"]).apply()
            rejected(lambda: projects.launch(Plan(project), "check"))


def inventory(root):
    app = root / "files"
    projects.change(Plan(app), "new", ["mixed", "dashboard"]).apply()
    source = app / "Notes.gui"
    source.write_text("component Main { Panel {} }")
    projects.change(Plan(app), "include", ["Notes.gui"]).apply()
    assert "Notes.gui" in projects.load(Plan(app))["pages"]
    for operation, name in [
        ("include", "Notes.gui"),
        ("include", "../outside"),
        ("exclude", "analysis.lua"),
        ("exclude", projects.MODULE),
    ]:
        rejected(lambda: projects.change(Plan(app), operation, [name]))
    undo = projects.change(Plan(app), "exclude", ["Notes.gui"]).apply()
    assert source.exists() and "Notes.gui" not in projects.load(Plan(app))["pages"]
    undo.apply()
    assert "Notes.gui" in projects.load(Plan(app))["pages"]
    for key in ("sdk", "toolchain"):
        undo = projects.change(Plan(app), "select", [key, str(app / "missing")]).apply()
        rejected(lambda: projects.launch(Plan(app), "check"))
        undo.apply()
    projects.launch(Plan(app), "check")


def books(root):
    os.environ["XDG_DATA_HOME"] = str(root)
    spec = importlib.util.spec_from_file_location(
        "books",
        ROOT / "examples/books/books.py",
        submodule_search_locations=[str(ROOT / "examples/books")],
    )
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    changes = []
    values = {}

    def changed(k, v):
        changes.append(k)
        values[k] = v

    host = SimpleNamespace(
        properties=SimpleNamespace(
            set=changed,
            update=lambda fields: [changed(k, v) for k, v in fields.items()],
        )
    )
    model = module.Books(host, None)
    model.on_start()
    model.add()
    model.dismiss()
    assert len(values["rows"]) == 2
    assert (values["income"], values["expense"]) == (3200, 78)
    model.edit("2")
    model.switch_account()
    assert model.account == "日常" and model.mode == "edit"
    model.draft = "Food, bad"
    model.save()
    assert model.mode == "edit" and changes.count("rows") == 1
    model.draft = "Food, -125"
    model.save()
    assert changes.count("rows") == changes.count("expense") == 2
    assert (values["income"], values["expense"]) == (3200, 125)
    model.remove("2")
    model.dismiss()
    assert len(values["rows"]) == 2
    model.add()
    model.draft = "Bonus, 500"
    model.save()
    model.theme()
    export = root / "out.csv"

    async def select(action, path=""):
        task = asyncio.create_task(action())
        await asyncio.sleep(0)
        assert model.files.pending and model.fileDialog in ("open", "save")
        model._file_selected(str(path))
        await task
        assert not model.files.pending and not model.fileDialog

    for choose in (model.export_csv, model.load_csv):
        rows = list(values["rows"])
        asyncio.run(select(choose))
        assert rows == values["rows"] and not export.exists()
    asyncio.run(select(model.export_csv, export))
    assert "Bonus,500" in export.read_text()
    model.remove("3")
    model.confirm()
    asyncio.run(select(model.load_csv, export))
    assert len(values["rows"]) == 5
    export.write_text("category,amount\nA,1\nB,broken\n")
    asyncio.run(select(model.load_csv, export))
    model.switch_account()
    assert model.account == "储蓄" and not model.committed()
    model.add()
    model.draft = "Deposit, 250"
    model.save()
    assert model.income == 250 and model.expense == 0
    model.transfer("save", root / "savings.csv")
    assert (root / "savings.csv").read_text(
        encoding="utf-8-sig"
    ) == "category,amount\nDeposit,250\n"
    model.on_stop()
    model = module.Books(host, None)
    model.on_start()
    assert (
        model.dark
        and len(values["rows"]) == 5
        and any("Food" in r["title"] for r in values["rows"])
    )
    rules = (ROOT / "examples/books/rules.py").read_text()
    connection = model.db
    model.edit("2")
    model.draft = "Unsaved, -1"
    income = model.income
    model.reload_rules(
        rules.replace("return income, expense", "return income + 1, expense")
    )
    assert model.db is connection and model.income == income + 1
    assert model.editKey == "2" and model.draft == "Unsaved, -1"
    previous = model.validate, model.totals, model.version
    connection.execute("delete from records where id=2")
    rejected(lambda: model.reload_rules(rules))
    connection.rollback()
    rejected(
        lambda: model.reload_rules(
            rules.replace("return totals(records)", "return True, 0")
        )
    )
    assert (model.validate, model.totals, model.version) == previous
    assert model.draft == "Unsaved, -1"
    model.reload_rules(rules)
    assert model.income == income
    model.on_stop()


def publishing(root):
    from studio_release import python_imports

    stage = root.parent / "发布资源"
    stage.mkdir()
    (stage / "main.py").write_text("from simple import Model\nfrom .rules import run\n")
    (stage / "rules.py").write_text("from . import rates\nimport decimal\n")
    rejected(lambda: python_imports(stage, "main.py"))
    (stage / "rates.py").write_text(
        "from . import rules\nfrom external import rate\nraise RuntimeError()\n"
    )
    assert python_imports(stage, "main.py") == {"decimal", "external"}

    projects.STATE = root.parent / "state"
    os.environ.update(
        STUDIO_TOOLS=str(ROOT / "tools"),
        STUDIO_PAGE="",
        STUDIO_PYTHON=sys.executable,
        STUDIO_ROOT=str(root),
        STUDIO_PYTHON_HOME=sys.base_prefix,
    )
    spec = importlib.util.spec_from_file_location(
        "center", ROOT / "ui/project/center.py"
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    projects.change(Plan(root), "new", ["python", "dashboard"]).apply()
    sentinel = root / "executed"
    (root / "model.py").write_text(
        "from pathlib import Path\nPath(" + repr(str(sentinel)) + ").touch()"
    )
    values = {}
    center = module.Center(
        SimpleNamespace(properties=SimpleNamespace(set=values.__setitem__)), None
    )
    center.on_start()
    center.member = "customer"
    center.sample = "示例"
    center.dispatch_model("string")
    assert values["ready"]
    center.dispatch_apply()
    center.member = "accept"
    center.sample = "string"
    center.dispatch_model("action")
    center.dispatch_apply()
    cfg = json.loads((root / "Main.preview.json").read_bytes())
    assert cfg["bindings"]["commands"]["accept"] == ["string"]
    assert cfg["resources"]["script.customer"] == "示例"
    center.dispatch_undo()
    center.member = "count"
    center.sample = "true"
    center.dispatch_model("number")
    assert not values["ready"] and not sentinel.exists()
    center.pattern = "(component) Main"
    center.replacement = r"\1 TestPage"
    center.dispatch_source("replace-regex")
    assert values["ready"] and "TestPage" in values["report"]
    center.dispatch_source("search")
    assert not sentinel.exists() and "Main.gui" in values["report"]
    center.dispatch_profile()
    assert "windows-x64" in values["report"] and not sentinel.exists()
    center.dispatch_inspect("release version 1.2.3")
    center.dispatch_pack()
    assert "windows-x64.json" in values["status"] and center.task is None
    center.dispatch_apply()
    profile = root / "windows-x64.json"
    assert json.loads(profile.read_bytes())["version"] == "1.2.3"
    center.dispatch_inspect("release output 输出 目录")
    center.dispatch_apply()
    center.dispatch_profile()
    assert "输出 目录" in values["report"]
    center.dispatch_undo()
    assert "output" not in json.loads(profile.read_bytes())
    (root / "model.py").unlink()
    center.dispatch_profile()
    assert "model.py" in values["report"] and not sentinel.exists()


def debug_actions():
    from diagnostics import Diagnostics

    project = ROOT / "examples/ledger"
    source = (project / "ledger.py").read_text()
    for method, statement, args, code in (
        ("add", "key = str(self.next_id)", "[]", 0),
        ("edit", "name, amount = self.records[key]", '["missing"]', 1),
    ):
        line = source[: source.index(statement)].count("\n") + 1
        result = subprocess.run(
            [
                sys.executable,
                "-B",
                ROOT / "tools/debug_action.py",
                project,
                method,
                str(line),
                args,
            ],
            input=b"step\ncontinue\n",
            capture_output=True,
            timeout=10,
        )
        assert result.returncode == code, result.stderr
        first, rest = result.stdout.split(b"\n", 1)
        trace = Diagnostics(project)
        trace.debug_entry = "ledger.py"
        trace.feed(first + b"\n")
        assert trace.paused and f"ledger.py:{line}" in trace.command
        trace.feed(rest, True)
        if code:
            assert (
                "KeyError" in trace.command
                and trace.positions["exception"][1]
                == source.rindex("\n", 0, source.index(statement)) + 1
            )
        else:
            assert (
                trace.values["key"] == "'3'"
                and f"ledger.py:{line + 1}" in trace.command
            )
            assert "动作完成" in trace.render(0)


def command_feedback(root):
    from diagnostics import Diagnostics

    trace = Diagnostics(root)
    trace.feed(b'STUDIO {"kind":"command","busy":true}\n')
    trace.feed(b'STUDIO {"kind":"property","name":"count","value":1}\n')
    assert trace.values["count"] == 1 and trace.command_busy
    trace.feed(b'STUDIO {"kind":"command","busy":false}')
    assert trace.command_busy
    trace.feed(b"\n")
    assert not trace.command_busy and trace.values["count"] == 1


def live_feedback(root):
    from live_session import LiveSession
    from diagnostics import Diagnostics

    project = root / "live"
    projects.change(Plan(project), "new", ["python", "blank"]).apply()
    plan = Plan(project)
    app = json.loads(plan.read("app.json"))
    live = LiveSession(project, app, projects.assets(plan))
    trace = Diagnostics(project)
    trace.live = live.receive

    def notify(version, state, session=live.session):
        msg = "STUDIO " + json.dumps(
            dict(
                kind="live",
                session=session,
                version=version,
                state=state,
                duration_ns=1500000,
            )
        )
        trace.feed(msg[:19].encode())
        trace.feed(msg[19:].encode() + b"\n")

    with live.folder:
        notify(1, "applied", "old-session")
        assert live.active == 0
        notify(1, "applied")
        assert live.active == 1
        entry = project / live.entry
        text = entry.read_text()
        entry.write_text(text + "# change\n")
        assert live.sync()
        page = project / live.page
        original = page.read_text()
        page.write_text(original + "\n")
        assert live.sync()
        notify(3, "waiting")
        notify(2, "rejected")
        assert live.state == "等待动作结束" and live.active == 1
        notify(3, "applied")
        notify(2, "applied")
        notify(3, "rejected")
        notify(4, "applied")
        assert live.state == "已生效" and live.active == 3 and live.duration == "1.5 ms"
        assert not (live.root / ".studio-updates/2").exists()
        assert (
            live.root / ".studio-updates/3" / live.entry
        ).read_text() == entry.read_text()
        page.unlink()
        assert live.sync() and live.state == "同步失败" and live.active == 3
        page.write_text(original)
        assert live.sync() and live.saved == 4
        assert live.receive(
            dict(
                session=live.session,
                version=4,
                state="rejected",
                source={"file": "application:" + live.page},
                message="page error",
                duration_ns=5000,
            )
        )
        assert live.position == (live.sources[live.page], 0, 1)
        page.write_text(original + "\n")
        assert live.sync() and live.saved == 5
        notify(5, "applied")
        (live.root / ".studio-live").unlink()
        assert live.sync() and live.revoked
        entry.write_text(text)
        assert not live.sync() and live.saved == 5
        notify(5, "revoked")
        assert not live.root.exists()
    assert not live.root.exists() and not (project / ".studio-live").exists()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        debug_actions()
        author(root)
        command_feedback(root)
        live_feedback(root)
        os.environ["PATH"] = str(projects.BUILD) + os.pathsep + os.environ["PATH"]
        projects.STATE = root / "state"
        templates(root)
        inventory(root)
        books(root)
        if os.name == "nt":
            publishing(root / "发布")
