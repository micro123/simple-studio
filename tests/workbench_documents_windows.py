"""Document, Dock and recovery regression using current semantic identities and bounds."""

import argparse
import ctypes
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

import win32con
import win32gui
from edit_run_automation import capture, connect, write_text
from project_navigation_win32 import View

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))


def exercise(build, devtools, output, light):
    output.mkdir(parents=True)
    project = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/counter", output / "project"
    )
    for name in ("Second", "Third", "Fourth"):
        (project / (name + ".gui")).write_text(
            f'component Main {{ Panel Root {{ TextBlock Title {{ Text: "{name}"; }} }} }}',
            encoding="utf-8",
        )
    workspace = output / "session.workspace"
    originals = {p.name: p.read_bytes() for p in project.glob("*.gui")}
    env = dict(
        os.environ,
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
    )
    app_id = "workbench-documents-" + str(os.getpid())
    process = client = window = None

    def start(reopen=False):
        nonlocal process, client, window
        command = [
            build / "simple-studio.exe",
            "--workspace",
            workspace,
            "--automation",
            app_id,
        ]
        if not reopen:
            command += ["--project", project, "--entry", "Main.gui"]
            if light:
                command += ["--light"]
        with (output / ("reopened.log" if reopen else "studio.log")).open("wb") as log:
            process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
        client = connect(app_id, devtools, process)
        (window,) = client.windows()
        window.locator(automation_id="CloseTab").wait("visible")
        if reopen:
            window.locator(automation_id="RecoveryNotice").wait("visible")
            window.layout_stable()
            capture(window, output, "restored-layout")

    def item(name):
        return window.find_one(automation_id=name)

    def editor(name):
        return window.find_one(automation_id="source:" + name)

    def activate(name, code=True):
        if not item("Files").describe()["visible"]:
            item("Explorer").invoke()
        window.locator(automation_id="Files").wait("visible")
        window.locator(
            root=item("Files"), role="Button", name__contains=name
        ).find_one().select()
        window.until(
            lambda s: any(n["automation_id"] == "source:" + name for n in s["nodes"])
        )
        if code:
            item("CodeView").invoke()
            window.locator(automation_id="source:" + name).wait("visible")
        window.layout_stable()

    def command(query):
        item("QuickCommand").invoke()
        search = window.locator(
            role="TextBox", name="Search commands", visible=True
        ).wait("visible")
        search.set_value(query)
        window.layout_stable()
        matches = window.find_all(role="Button", name__contains=query, visible=True)
        assert len(matches) == 1, [(n.describe()["name"]) for n in matches]
        matches[0].invoke()
        window.locator(role="TextBox", name="Search commands", visible=True).wait(
            "hidden"
        )
        window.layout_stable()

    def tabs():
        return [
            n
            for n in window.snapshot()["nodes"]
            if n["role"] == "Button" and n["name"].startswith("Dock tab doc-")
        ]

    def named_tab(name):
        return next(n for n in tabs() if name in n["value"])

    def wait_disk(predicate):
        window.until(
            lambda _: (
                workspace.exists() and predicate(json.loads(workspace.read_bytes()))
            ),
            timeout=12,
        )
        return json.loads(workspace.read_bytes())

    def groups(node):
        if node is None:
            return []
        if node["kind"] == "tabs":
            return [node]
        return [g for child in node["children"] for g in groups(child)]

    def close():
        nonlocal client
        window.manage("window_close")
        client.close()
        client = None
        assert process.wait(15) == 0

    try:
        start()
        item("CodeView").invoke()
        source = editor("Main.gui")
        identity = source.describe()["node"]
        original = originals["Main.gui"].decode("utf-8").replace("\r\n", "\n")
        changed = "// document baseline\n" + original
        write_text(window, source, changed)
        window.until(lambda _: editor("Main.gui").describe()["value"] == changed)
        item("CloseTab").invoke()
        window.locator(automation_id="Confirm").wait("visible")
        assert "Main.gui" in item("Question").describe()["value"]
        capture(window, output, "dirty-confirm")
        item("Cancel").invoke()
        window.locator(automation_id="Confirm").wait("hidden")
        assert editor("Main.gui").describe()["node"] == identity
        assert editor("Main.gui").describe()["value"] == changed
        assert (project / "Main.gui").read_bytes() == originals["Main.gui"]
        item("Save").invoke()
        window.until(
            lambda _: (project / "Main.gui").read_text(encoding="utf-8") == changed
        )
        item("CloseTab").invoke()
        window.locator(automation_id="source:Main.gui").wait("gone")
        activate("Main.gui")
        assert editor("Main.gui").describe()["value"] == changed
        print("single close/cancel/save/reopen passed", flush=True)

        activate("Second.gui")
        command("固定或取消固定文档")
        activate("Third.gui")
        third = editor("Third.gui")
        third_original = third.describe()["value"]
        write_text(window, third, third_original + "\n// third unsaved")
        activate("Fourth.gui")
        command("关闭其他未修改文档")
        window.until(lambda _: len(tabs()) == 3)
        assert {
            next(
                name
                for name in ("Second.gui", "Third.gui", "Fourth.gui")
                if name in n["value"]
            )
            for n in tabs()
        } == {"Second.gui", "Third.gui", "Fourth.gui"}
        command("关闭全部未修改文档")
        window.until(lambda _: len(tabs()) == 2)
        assert all("Fourth.gui" not in n["value"] for n in tabs())
        capture(window, output, "fixed-and-dirty-kept")
        activate("Third.gui")
        item("Undo").invoke()
        window.until(
            lambda _: editor("Third.gui").describe()["value"] == third_original
        )
        activate("Second.gui")
        command("固定或取消固定文档")
        print("batch close retains fixed and dirty documents passed", flush=True)

        activate("Main.gui")
        activate("Second.gui")
        command("向右拆分文档")
        capture(window, output, "split")
        source_tab, target_tab = named_tab("Second.gui"), named_tab("Main.gui")
        sx, sy, sw, sh = source_tab["bounds"]
        tx, ty, tw, th = target_tab["bounds"]
        view = View(process, "Simple Studio - Project")
        for kind, x, y in (
            (win32con.WM_MOUSEMOVE, sx + sw / 2, sy + sh / 2),
            (win32con.WM_LBUTTONDOWN, sx + sw / 2, sy + sh / 2),
            (win32con.WM_MOUSEMOVE, sx + sw / 2 - 20, sy + sh / 2),
            (win32con.WM_MOUSEMOVE, tx + tw / 2, ty + th / 2),
            (win32con.WM_LBUTTONUP, tx + tw / 2, ty + th / 2),
        ):
            point = round(x * view.scale) | (round(y * view.scale) << 16)
            win32gui.PostMessage(
                view.window,
                kind,
                int(kind in (win32con.WM_LBUTTONDOWN, win32con.WM_MOUSEMOVE)),
                point,
            )
            time.sleep(0.2)
        keys = {n["name"].removeprefix("Dock tab ") for n in tabs()}
        data = wait_disk(
            lambda s: any(
                keys <= set(g["panes"])
                for h in s["layout"]["hosts"]
                for g in groups(h["root"])
            )
        )
        assert len(data["documents"]) == 3
        capture(window, output, "merged")
        print("bounded cross-group tab drag passed", flush=True)

        activate("Main.gui", code=False)
        item("CanvasView").invoke()
        window.locator(automation_id="Toolbox").wait("visible")
        before = item("Toolbox").describe()["node"]
        command("停靠或归还工具箱与控件树")
        window.locator(automation_id="Toolbox").wait("hidden")
        assert item("Toolbox").describe()["node"] == before
        capture(window, output, "tools-hidden")
        command("停靠或归还工具箱与控件树")
        window.locator(automation_id="Toolbox").wait("visible")
        assert item("Toolbox").describe()["node"] == before
        capture(window, output, "tools-shown")
        print("tool hide/show retains registered content identity passed", flush=True)
        before_bounds = win32gui.GetWindowRect(view.window)
        win32gui.SetWindowPos(
            view.window,
            0,
            0,
            0,
            round(940 * view.scale),
            round(620 * view.scale),
            win32con.SWP_NOMOVE | win32con.SWP_NOACTIVATE | win32con.SWP_NOZORDER,
        )
        capture(window, output, "narrow-workbench")
        assert item("CloseTab").describe()["visible"]
        left, top, right, bottom = before_bounds
        win32gui.SetWindowPos(
            view.window,
            0,
            left,
            top,
            right - left,
            bottom - top,
            win32con.SWP_NOACTIVATE | win32con.SWP_NOZORDER,
        )
        window.layout_stable()

        activate("Main.gui")
        write_text(window, editor("Main.gui"), changed + "// recovered A\n")
        activate("Third.gui")
        write_text(window, editor("Third.gui"), third_original + "\n// recovered B")
        recovery = workspace.with_suffix(".workspace.recovery")
        window.until(
            lambda _: (
                recovery.exists()
                and len(json.loads(recovery.read_bytes())["drafts"]) >= 2
            ),
            timeout=12,
        )
        capture(window, output, "before-interruption")
        client.close()
        client = None
        process.kill()
        process.wait(10)
        start(True)
        activate("Main.gui")
        assert "recovered A" in editor("Main.gui").describe()["value"]
        activate("Third.gui")
        assert "recovered B" in editor("Third.gui").describe()["value"]
        assert (project / "Third.gui").read_bytes() == originals["Third.gui"]
        capture(window, output, "recovered")
        external = originals["Third.gui"] + b"\n// external writer\n"
        (project / "Third.gui").write_bytes(external)
        item("Save").invoke()
        window.locator(automation_id="Status").wait(lambda n: "外部修改" in n["value"])
        assert (project / "Third.gui").read_bytes() == external
        assert "recovered B" in editor("Third.gui").describe()["value"]
        window.manage("window_close")
        window.locator(automation_id="Confirm").wait("visible")
        item("Cancel").invoke()
        assert "recovered B" in editor("Third.gui").describe()["value"]
        window.manage("window_close")
        window.locator(automation_id="Confirm").wait("visible")
        item("Discard").invoke()
        client.close()
        client = None
        assert process.wait(15) == 0
        print(
            "two-document interruption recovery, external conflict, exit cancel/discard passed",
            flush=True,
        )
    except Exception:
        if client:
            capture(window, output, "failure")
        raise
    finally:
        if client:
            client.close()
        if process and process.poll() is None:
            process.terminate()
            process.wait(10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run = args.output.resolve() / f"run-{time.time_ns()}"
    for light in (False, True):
        exercise(
            args.build.resolve(),
            args.devtools.resolve(),
            run / ("light" if light else "dark"),
            light,
        )


if __name__ == "__main__":
    main()
