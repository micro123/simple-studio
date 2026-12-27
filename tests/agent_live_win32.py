"""Test editor, live/drop/restart and MCP in a real Windows workbench."""

import ctypes
import os
import shutil
import subprocess
import sys
import threading
import time
from http.server import ThreadingHTTPServer
from pathlib import Path

import agent_project_flow as qa
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, ctrl, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build, out = (Path(arg).resolve() for arg in sys.argv[1:3])
out.mkdir(parents=True)
env = dict(
    os.environ,
    OPENAI_API_KEY="fixture",
    OPENAI_BASE_URL="http://127.0.0.1:1/v1",
    XDG_STATE_HOME=str(out / "state"),
)
books = shutil.copytree(qa.kit / "examples/books", out / "账本")
untouched = (books / "Main.gui").read_bytes()


def live(root=books, scope="Main.gui"):
    (state,) = qa.ask(root, "当前编辑了什么？", [("workbench_snapshot", {})], scope)
    return state


def menu(v, x, y, name):
    point = round(x * v.scale) | (round(y * v.scale) << 16)
    for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
        win32gui.PostMessage(
            v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
        )
    time.sleep(0.32)
    capture(v).save(out / (name + ".png"))


def start(root, page, log):
    return launch(
        out / (log + ".log"),
        [
            build / "simple-studio.exe",
            "--project",
            root,
            "--entry",
            page,
            "--workspace",
            out / (log + ".workspace"),
            "--verbose",
        ],
        env=env,
    )


with ThreadingHTTPServer(("127.0.0.1", 0), qa.Provider) as qa.server:
    threading.Thread(target=qa.server.serve_forever, daemon=True).start()
    counter = shutil.copytree(qa.kit / "examples/counter", out / "counter")
    with start(counter, "Main.gui", "properties") as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.4)
        v.press(key.VK_F9)
        wait("panel=Panel.Background")
        time.sleep(0.35)
        v.click(547, 222)
        wait("panel=TextBlock.Text")
        time.sleep(0.35)
        menu(v, 800, 228, "text-menu")
        v.press(key.VK_ESCAPE)
        state = live(counter)
        field = state["property"]
        assert "designer" not in state and field["name"] == "Text"
        assert field["literal"] == "script.count" and field["localCount"] == 1, field
        menu(v, 800, 281, "size-menu")
        v.press(key.VK_ESCAPE)
        size = live(counter)["property"]
        assert (
            size["id"] == field["id"]
            and size["name"] == "FontSize"
            and size["literal"] == "32"
        ), size
        v.click(546, 260)
        wait("panel=TextBlock.Text")
        time.sleep(0.35)
        phase = live(counter)["property"]
        assert phase["id"] != field["id"] and phase["literal"] == "script.phase", phase
        assert "property" not in live(counter, "Other.gui")
        v.close()
        assert proc.wait(6) == 0
    with start(books, "Main.gui", "first") as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.45)
        before = live()
        assert before["connected"] and before["active"] == "Main.gui", before
        assert not live(scope="Edit.gui").get("active")
        assert not live(out)["connected"]
        v.click(420, 168)
        ctrl(v, "A")
        time.sleep(0.2)
        assert "SwitchAccount" in live()["selection"]["text"]
        menu(v, 454, 185, "source")
        v.press(key.VK_ESCAPE)
        time.sleep(0.18)
        review = subprocess.Popen(
            [
                qa.python,
                "-B",
                "-X",
                "utf8",
                qa.source / "tests/agent_review.py",
                build,
                books,
            ],
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
        )
        assert review.stdout.readline().strip() == b"ready"
        v.click(420, 168)
        ctrl(v, "A")
        for c in "component Test { Button Unsaved { } }":
            win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
        wait("dirty=1")
        time.sleep(0.25)
        result, _ = review.communicate(b"check\n", timeout=10)
        assert review.returncode == 0 and b"blocked" in result
        print(result.decode().strip())
        info, rows, delta = qa.ask(
            books,
            "未保存控件和磁盘有什么不同？",
            [
                ("workbench_snapshot", {}),
                qa.project("nodes", "Unsaved"),
                qa.project("diff", file="Main.gui"),
            ],
            "Main.gui",
        )
        assert (
            info["documents"]["Main.gui"]["dirty"]
            and "Unsaved" in str(rows)
            and "Unsaved" in str(delta)
        ), (info, rows)
        assert before["documents"] != info["documents"] and rows["rows"][0][
            "version"
        ].startswith("editor:")
        assert (books / "Main.gui").read_bytes() == untouched
        capture(v).save(out / "dirty.png")
    state, rows = qa.ask(
        books,
        "关闭工作台后使用什么版本？",
        [("workbench_snapshot", {}), qa.project("nodes", "SwitchAccount")],
        "Main.gui",
    )
    assert not state["connected"] and rows["rows"][0]["version"].startswith("disk:")
    with start(books, "Main.gui", "second") as (proc, wait):
        wait("file=Main.gui")
        v = View(proc, "Simple Studio - Project")
        time.sleep(0.45)
        assert not live()["documents"]["Main.gui"]["dirty"]
        v.click(27, 330)
        wait("design=1 ")
        time.sleep(0.5)
        state = live()
        assert state["designer"]["type"] == "Grid", state
        capture(v).save(out / "design.png")
        assert state["property"]["origin"] and state["designer"]["columnWidths"]
        for x, y, name in [
            (100, 120, "tools"),
            (840, 577, "property"),
            (951, 424, "bind"),
            (1001, 424, "event"),
            (1054, 424, "theme"),
            (624, 173, "canvas"),
            (141, 420, "file"),
        ]:
            menu(v, x, y, name)
            v.press(key.VK_ESCAPE)
            time.sleep(0.22)
        assert live()["designer"]["name"] == "SwitchAccount"
        v.press(key.VK_ESCAPE)
        v.close()
        assert proc.wait(6) == 0
    if len(sys.argv) > 3:
        for name, page, files in [
            (
                "player",
                "Settings.gui",
                [
                    Path(sys.argv[3]) / p
                    for p in ("Settings.gui", "SettingsParts.gui", "Theme.gui")
                ],
            ),
            ("analysis", "AnalysisWorkbench.gui", [Path(sys.argv[4])]),
            ("studio", "Workbench.gui", [qa.source / "ui/Workbench.gui"]),
        ]:
            folder = out / name
            folder.mkdir()
            for path in files:
                shutil.copy2(path, folder)
            with start(folder, page, name) as (proc, wait):
                wait("file=" + page)
                v = View(proc, "Simple Studio - Project")
                time.sleep(0.48)
                v.click(425, 170)
                ctrl(v, "A")
                time.sleep(0.18)
                shot = live(folder, page)
                assert (
                    shot["active"] == page and "component " in shot["selection"]["text"]
                ), str(shot)[:250]
                (reports,) = qa.ask(
                    folder,
                    "当前工作台有哪些问题？",
                    [("studio_diagnose", {"topic": "problems"})],
                    inspect=False,
                    diagnose=True,
                )
                assert reports["connected"] and isinstance(reports["report"], list)
                capture(v).save(out / (name + ".png"))
                v.close()
                assert proc.wait(6) == 0
    qa.server.shutdown()
print("Live, isolation, disk fallback, restart passed")
