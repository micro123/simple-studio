"""Run the shipped mixed ledger twice, using only the deployed runtime."""

import ctypes
import json
import os
import sqlite3
import sys
import time
import uuid
import win32gui
from contextlib import closing
from pathlib import Path
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
kit, out = (Path(x).resolve() for x in sys.argv[1:])
sys.path.insert(0, str(kit / "tools"))
from native_gui_automation import Client
from authoring import Plan
import studio_project as projects
import studio_release as release

out.mkdir(parents=True)
root = out / "ledger"
package = out / "package"
package.mkdir()
os.environ.update(XDG_STATE_HOME=str(out / "state"))
start = time.monotonic()
projects.change(Plan(root), "new", ["mixed", "ledger"]).apply()
profile = json.loads((kit / "examples/windows-x64.json").read_bytes())
meta = release.package(root, profile, package)
print("package", time.monotonic() - start, flush=True)
data = out / "data"
data.mkdir()
env = release.clean_env(package)
env.update(XDG_DATA_HOME=str(data), XDG_CONFIG_HOME=str(data), USERPROFILE=str(data))
os.chdir(package)


def rows(file):
    with closing(sqlite3.connect(data / meta["application"] / file)) as db:
        return db.execute("select category,amount from records order by id").fetchall()


def shot(view, name):
    time.sleep(0.15)
    capture(view).save(out / (name + ".png"))


def node(key, w=None):
    return (w or main).locator(automation_id=key)


def click(key, w=None):
    node(key, w).wait("enabled").invoke()


def expect(key, text, w=None):
    node(key, w).wait(lambda n: n["visible"] and text in n["value"])


def fill(text):
    node("Draft", edit).wait("visible").set_value(text)
    expect("Draft", text, edit)
    click("Save", edit)


for attempt in (1, 2):
    endpoint = "accounts-" + uuid.uuid4().hex
    with launch(
        out / f"app-{attempt}.log",
        [
            package / meta["args"][0],
            *meta["args"][1:],
            "--automation",
            endpoint,
            "--diagnostics",
            "--observe",
            "message,account,summary,window,draft",
        ],
        env=env,
    ) as (p, wait):
        wait('"kind":"automation"')
        with Client.connect(
            meta["application"], endpoint, devtools=kit / "simple-native-devtools.exe"
        ) as client:
            main, edit, confirm = client.windows()
            view = View(p, "Books Main")

            expect("Account", "日常")
            expect("Summary", "3,122")
            if attempt == 1:
                shot(view, "daily")
                click("SwitchAccount")
                expect("Account", "储蓄")
                expect("Summary", "结余   0")
                shot(view, "empty")
                click("Add")
                fill("Deposit, bad")
                expect("Message", "金额需要整数", edit)
                editor = View(p, "Books Edit")
                shot(editor, "invalid")
                assert not rows("savings.sqlite")
                click("SwitchAccount")
                expect("Message", "请先完成", edit)
                fill("Deposit, 250")
                expect("Summary", "结余   250")
                click("Theme")
                click("Reconcile")
                expect("Message", "结余 250")
                shot(view, "dark")
                click("SwitchAccount")
                expect("Summary", "3,122")
                click("SwitchAccount")
                expect("Summary", "结余   250")
            else:
                click("SwitchAccount")
                expect("Summary", "结余   250")
                shot(view, "restored")
                view.click(108, 177)
                expect("Draft", "Deposit", edit)
                fill("Deposit, 360")
                expect("Summary", "结余   360")
                view.click(495, 177)
                dialog = View(p, "Books Confirm")

                def modal(visible):
                    deadline = time.monotonic() + 5
                    while (
                        bool(win32gui.IsWindowVisible(dialog.window)) != visible
                        or bool(win32gui.IsWindowEnabled(view.window)) == visible
                    ):
                        assert time.monotonic() < deadline, "modal window state"
                        time.sleep(0.03)

                modal(True)
                shot(dialog, "confirm")
                click("DismissButton", confirm)
                modal(False)
                assert rows("savings.sqlite") == [("Deposit", 360)]
                view.click(495, 177)
                modal(True)
                click("ConfirmDelete", confirm)
                expect("Summary", "结余   0")
                click("SwitchAccount")
                expect("Summary", "3,122")
                shot(view, "final")
            assert rows("books.sqlite") == [("工资", 3200), ("日用品", -78)]
            assert rows("savings.sqlite") == (
                [("Deposit", 250)] if attempt == 1 else []
            )
        view.close()
        assert p.wait(8) == 0
        print("round", attempt, time.monotonic() - start, flush=True)


lua = out / "lua"
projects.change(Plan(lua), "new", ["lua", "ledger"]).apply()
app = json.loads((lua / "app.json").read_bytes())
endpoint = "books-" + uuid.uuid4().hex
with launch(
    out / "lua.log",
    [
        kit / "simple-app-host.exe",
        lua,
        "--renderer",
        "software",
        "--automation",
        endpoint,
    ],
) as (p, wait):
    wait('"kind":"automation"')
    with Client.connect(
        app["applicationId"], endpoint, devtools=kit / "simple-native-devtools.exe"
    ) as client:
        main, edit, confirm = client.windows()
        expect("Summary", "3122")
        click("SwitchAccount")
        expect("Account", "储蓄")
        click("Add")
        fill("Sample, 90")
        expect("Summary", "结余   90")
        click("SwitchAccount")
        expect("Summary", "3122")
        click("SwitchAccount")
        expect("Summary", "结余   90")
        view = View(p, "Books Main")
        shot(view, "lua")
    view.close()
    assert p.wait(8) == 0
print("lua session passed")
