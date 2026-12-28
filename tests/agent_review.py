"""Exercise local, versioned review on disposable project files only."""

import os
import shutil
import sys
import tempfile
from pathlib import Path

build = Path(sys.argv[1]).resolve()
kit = (
    build
    if (build / "tools/studio_agent.py").is_file()
    else Path(__file__).resolve().parents[1]
)
sys.path.insert(0, str(kit / "tools"))
os.environ["STUDIO_BUILD"] = str(build)
from agent_edits import Review
from agent_project import Project


def rejected(message, fn, *args):
    try:
        fn(*args)
    except ValueError as error:
        assert message in str(error), error
    else:
        raise AssertionError("Expected rejection " + message)


def edit(name, before, after):
    return {
        "file": name,
        "reason": "便于核对界面与计数规则",
        "before": before,
        "after": after,
    }


if len(sys.argv) > 2:
    # The live runner changes the editor buffer after preview.
    books = Path(sys.argv[2]).resolve()
    project = Project(books, "Main.gui")
    assert (
        project.snapshot["connected"]
        and not project.snapshot["documents"]["Main.gui"]["dirty"]
    )
    original = (books / "Main.gui").read_bytes()
    review = Review(
        books,
        "Main.gui",
        [edit("Main.gui", "收支账本", "我的账本")],
        project.versions,
        True,
    )
    ticket = review.preview()["ticket"]
    print("ready", flush=True)
    assert input() == "check"
    rejected("未保存", review.apply, ticket)
    assert (books / "Main.gui").read_bytes() == original
    print("Live dirty document blocked")
    sys.exit()


with tempfile.TemporaryDirectory(dir=build) as temp:
    root = shutil.copytree(kit / "examples/counter", Path(temp).resolve() / "项目")
    gui, lua = root / "Main.gui", root / "counter.lua"
    first = gui.read_bytes()
    second = lua.read_bytes()
    project = Project(root, "")
    for file in [gui, lua, root / "app.json"]:
        project.read(file.name)
    versions = project.versions
    title = edit(gui.name, '"Counter"', '"计数器"')
    step = edit(lua.name, "self.count + 1", "self.count + 2")
    size = edit(gui.name, "FontSize: 18", "FontSize: 20")

    def prepare(*edits):
        return Review(root, "", list(edits), versions, False)

    rejected("授权", prepare, edit("../Main.gui", "x", "y"))
    rejected("授权", prepare, edit("new.py", "x", "y"))
    rejected("唯一", prepare, edit(gui.name, "TextBlock", "x"))
    rejected("重叠", prepare, title, title)
    rejected("语法", prepare, edit(gui.name, "Panel Root", "}{"))
    rejected("语法", prepare, edit("app.json", '"script"', "???"))
    rejected("连接", Review, root, "", [title], versions, True)
    rejected("版本", Review, root, "", [title], {}, False)
    review = prepare(title, size, step)
    assert gui.read_bytes() == first and lua.read_bytes() == second
    rejected("失效", review.apply, None)
    old = review.preview()["ticket"]
    ticket = review.preview()["ticket"]
    rejected("失效", review.apply, old)
    lua.write_bytes(second + b"\n")
    rejected("冲突", review.apply, ticket)
    assert gui.read_bytes() == first
    lua.write_bytes(second)
    rejected("失效", review.apply, ticket)
    review.apply(review.preview()["ticket"])
    assert gui.read_bytes() == first.replace(b'"Counter"', '"计数器"'.encode()).replace(
        b"FontSize: 18", b"FontSize: 20"
    )
    assert b"self.count + 2" in lua.read_bytes()
    rejected("失效", review.apply, ticket)
    gui.write_bytes(first)
    rejected("冲突", review.apply, review.preview()["ticket"])
    assert b"self.count + 2" in lua.read_bytes()
    import authoring
    from unittest.mock import patch

    gui.write_bytes(first)
    lua.write_bytes(second)
    review = prepare(title, step)
    save = authoring.atomic

    def conflict(path, data):
        if path == lua:
            gui.write_bytes(first + b"external")
            raise OSError("injected failure")
        save(path, data)

    with patch.object(authoring, "atomic", conflict):
        rejected("外部修改", review.apply, review.preview()["ticket"])
    assert gui.read_bytes() == first + b"external" and lua.read_bytes() == second
print("Local review, scope, syntax, stale versions and reverse diff passed")
