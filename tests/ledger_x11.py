"""Design, reopen and run a generated ledger with real script and native backends."""

import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys
import tempfile
import time
from types import SimpleNamespace

from PIL import ImageGrab

import m4_x11 as ui
from layout_baseline import launch, wait_for
from project_x11 import wait_for_plan, workbench
from studio_project import HOST, HOST_OPTIONS, MODULE, Plan, change, build, load


def create_in_center(project):
    command = [
        sys.executable,
        "-B",
        ui.ROOT / "tools/studio_project.py",
        "center",
        project,
    ]
    with launch(command, ui.log, ui.env) as process:
        win = ui.show(process, "Simple Studio - Projects")
        ui.click(win, 227, 316)  # Ledger, using the default Python backend.
        ui.click(win, 135, 360)
        wait_for_plan(process, ui.env, ui.log)
        assert not list(project.iterdir())
        ui.click(win, 884, 575)
        wait_for(process, lambda: (project / "studio.json").is_file(), ui.log)
        ui.close_window(win)
        assert process.wait(timeout=8) == 0, ui.log.read_text()
    assert (project / "books.py").is_file()


def design(project):
    args = SimpleNamespace(studio=ui.BUILD / "simple-studio", light=False)
    page = project / "Main.gui"
    for before, after in [(24, 22), (22, 24)]:
        original = page.read_bytes()
        with workbench(args, ui.env, project) as v:
            v.key("shift+F9")
            v.expect("design=")
            time.sleep(0.35)
            v.click(390, 172)
            v.expect("设计    TextBlock")
            v.key("F6")
            v.xdo("type", "--delay", 45, "fontsize")
            v.expect(f"本地 {before}")
            v.click(950, 515)
            v.key("ctrl+a", *str(after))
            v.click(973, 663)
            v.expect("已应用 FontSize")
            v.key("ctrl+s")
            v.expect("已保存")
            assert page.read_bytes() == original.replace(
                f"FontSize: {before}".encode(), f"FontSize: {after}".encode(), 1
            )
            v.key("F7")
            v.expect("预览已显示")
            v.key("shift+F7")
            v.expect("预览已停止")
            v.close()


def exercise(project, kind):
    log = ui.log
    cmd = [
        sys.executable,
        "-B",
        ui.ROOT / "tools/studio_project.py",
        "run",
        project,
        "--diagnostics",
        "--observe",
        "summary,message",
    ]
    with launch(cmd, log, ui.env) as process:
        main = ui.show(process, "Books Main")

        def bar_pixels():
            chart = ImageGrab.grab(
                (24, 113, 536, 141), xdisplay=ui.env["DISPLAY"]
            ).convert("RGB")
            counts = {
                color: n for n, color in chart.getcolors(chart.width * chart.height)
            }
            return counts.get((57, 134, 213), 0), counts.get((223, 135, 83), 0)

        # The small expense must remain visible even when it is below 1/40 of the total.
        income, expense = bar_pixels()
        assert income > 0 and 0 < expense < income / 30, (income, expense)
        ui.click(main, 485, 43)
        dialog = ui.show(process, "Books Edit", 620)

        def save(text):
            ui.click(dialog, 78, 118)
            ui.xdo("key", "--delay", 75, "ctrl+a")
            ui.xdo("type", "--delay", 42, text)
            ui.click(dialog, 310, 210)

        save("Tea,bad")
        wait_for(process, lambda: "金额需要整数" in log.read_text(), log)
        assert ui.visible("Books Edit")
        save("Tea,-123")
        wait_for(process, lambda: not ui.visible("Books Edit"), log)
        ui.click(main, 88, 169)
        dialog = ui.show(process, "Books Edit", 620)
        save("Tea,-122")
        wait_for(process, lambda: not ui.visible("Books Edit"), log)
        ui.click(main, 445, 467)

        def result():
            return re.search(
                r'核对 3 笔    结余 ([\d,]+)(?:    耗时 ([\d.]+) ms)?"', log.read_text()
            )

        match = wait_for(process, result, log)
        print(kind, match[0].rstrip('"'), flush=True)
        assert kind == "lua" or match[2] is not None
        assert int(match[1].replace(",", "")) == 3000
        wait_for(process, lambda: bar_pixels()[1] > expense * 2, log)
        ui.click(main, 495, 170)
        confirm = ui.show(process, "Books Confirm", 620)
        ui.click(confirm, 318, 123)
        wait_for(process, lambda: not ui.visible("Books Confirm"), log)
        ui.click(main, 445, 467)
        wait_for(
            process, lambda: re.search("核对 2 笔    结余 3,?122", log.read_text()), log
        )
        if kind == "lua":
            # Empty Lua tables must keep the array type. Check the rendered model as
            # well as the backing records, then add an item to the empty list.
            for _ in range(2):
                ui.click(main, 495, 170)
                confirm = ui.show(process, "Books Confirm", 620)
                ui.click(confirm, 318, 123)
                wait_for(process, lambda: not ui.visible("Books Confirm"), log)
            wait_for(
                process,
                lambda: "收入   0       支出   0       结余   0" in log.read_text(),
                log,
            )
            wait_for(process, lambda: bar_pixels() == (0, 0), log)
            ui.click(main, 485, 43)
            dialog = ui.show(process, "Books Edit", 620)
            save("Lunch,-18")
            wait_for(
                process,
                lambda: "收入   0       支出   18       结余   -18" in log.read_text(),
                log,
            )
            wait_for(process, lambda: bar_pixels()[1] > income, log)
            assert '"kind":"script"' not in log.read_text()
        ui.close_window(main)
        assert process.wait(timeout=8) == 0, log.read_text()


def missing(project):
    def failed(needle):
        p = sp.run(
            [HOST, project, *HOST_OPTIONS, "--frames", "2"],
            env=ui.env,
            capture_output=True,
            text=True,
            timeout=10,
        )
        assert p.returncode and needle in p.stderr, p.stderr

    failed(MODULE)
    plugin = build(project, load(Plan(project)))
    shutil.copy2(plugin, project)
    manifest = project / "app.json"
    original = manifest.read_bytes()
    app = json.loads(original)
    app["script"]["services"] = ["ledger.missing"]
    manifest.write_text(json.dumps(app))
    try:
        failed("ledger.missing")
    finally:
        (project / MODULE).unlink()
        manifest.write_bytes(original)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="studio-ledger-") as directory:
        root = Path(directory)
        ui.log = root / "session.log"
        ui.env = dict(
            os.environ,
            HOME=directory,
            XDG_STATE_HOME=directory,
            XDG_DATA_HOME=directory,
            XDG_RUNTIME_DIR=directory,
            TMPDIR=directory,
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
        )
        ui.env.pop("WAYLAND_DISPLAY", None)
        project = root / "Python 账本"
        project.mkdir()
        create_in_center(project)
        design(project)
        # The design selection may be a dialog. Running must still open the main window.
        change(Plan(project), "select", ["page", "Edit.gui"]).apply()
        exercise(project, "python")

        lua = root / "Lua"
        change(Plan(lua), "new", ["lua", "ledger"]).apply()
        exercise(lua, "lua")

        # Follow the documented upgrade on the original project, retaining its data.
        source = project / "books.py"
        original = source.read_text()
        change(Plan(project), "add-native", []).apply()
        assert source.read_text() == original
        service = 'return await self.call_service("counter.math", "balance", amounts)'
        assert original.count("return sum(amounts)") == 1
        source.write_text(original.replace("return sum(amounts)", service))
        fresh = change(Plan(root / "Mixed"), "new", ["mixed", "ledger"])
        assert service in fresh.after["books.py"]
        assert (
            fresh.after["native/service.cpp"]
            == (project / "native/service.cpp").read_text()
        )
        missing(project)
        exercise(project, "mixed")
