"""Drive the installed project center and its packaged child apps by control ID."""

import ctypes
import json
import os
from pathlib import Path
import sys
import time
import uuid
import win32con
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
bin_dir, work = (Path(a).resolve() for a in sys.argv[1:3])
sys.path.insert(0, str(bin_dir / "tools"))
from native_gui_automation import Client

work.mkdir(parents=True)
root = work / "分析 project"
env = dict(
    os.environ,
    STUDIO_ROOT=str(work),
    STUDIO_TOOLS=str(bin_dir / "tools"),
    STUDIO_PAGE="",
    STUDIO_PYTHON=str(bin_dir / "python.exe"),
    PYTHONHOME=str(bin_dir),
    PYTHONUTF8="1",
    XDG_STATE_HOME=str(work / "state"),
    PATH=str(bin_dir) + os.pathsep + os.environ["PATH"],
)
env.pop("STUDIO_BUILD", None)
start = time.monotonic()
for attempt in range(2):
    endpoint = "projects-" + uuid.uuid4().hex
    with launch(
        work / f"center-{attempt}.log",
        [
            bin_dir / "simple-app-host.exe",
            bin_dir / "ui/project",
            "--renderer",
            "software",
            "--automation",
            endpoint,
        ],
        env=env,
    ) as (proc, wait):
        wait('"kind":"automation"')
        view = View(proc, "Simple Studio - Projects")

        def take(name):
            capture(view).save(work / (name + ".png"))

        with Client.connect(
            "studio.project.center",
            endpoint,
            devtools=bin_dir / "simple-native-devtools.exe",
        ) as c:
            (w,) = c.windows()

            def element(key):
                return w.locator(automation_id=key)

            def click(key):
                element(key).wait("enabled").invoke()

            def contains(key, text, timeout=5):
                try:
                    element(key).wait(lambda n: text in n["value"], timeout=timeout)
                except TimeoutError:
                    take("failure")
                    print(
                        key,
                        text,
                        element("Status").wait().info,
                        element("Report").wait().info["value"][:440],
                    )
                    raise

            def write(key, value):
                element(key).wait().set_value(str(value))
                contains(key, str(value))

            def apply(key):
                click(key)
                click("Apply")
                contains("Status", "已保存")

            def command(value):
                write("Query", value)
                apply("Inspect")

            if not attempt:
                take("start")
                write("Path", root)
                click("KindMixed")
                click("LayoutAnalysis")
                click("New")
                element("Apply").wait("visible")
                contains("Report", "analysis.lua")
                time.sleep(0.15)
                take("new")
                view.click(883, 575)
                contains("Status", "已保存")
                assert (root / "analysis.lua").is_file()
                print("create", time.monotonic() - start, flush=True)
                click("Manage")
                click("Pin")
                contains("Report", str(root))
                click("Inventory")
                contains("Report", "service.cpp")
                take("inventory")
                click("DebugBuild")
                contains("Report", "Debug")
                time.sleep(0.15)
                take("change")
                view.click(883, 575)
                contains("Status", "已保存")
                click("Profile")
                contains("Report", "发布需切换")
                click("Undo")
                contains("Status", "已整体撤销")
                (root / "长文件名 示例.txt").write_text("sample")
                command('include "长文件名 示例.txt"')
                click("Inventory")
                contains("Report", "长文件名 示例.txt    ←")
                click("Undo")
                contains("Status", "已整体撤销")
                assert "长文件名" not in (root / "assets.json").read_text()
                write("Query", "exclude Main.gui")
                click("Inspect")
                contains("Report", "不可移除")
                command("release version 1.0.7")
                apply("Fresh")
                apply("Summary")
                view.click(895, 251)
                contains("Report", "summary")
                click("Profile")
                contains("Report", "文件检查通过")
                take("profile")
                view.press(win32con.VK_TAB)
                time.sleep(0.15)
                take("keyboard")
                click("Manage")
                write("Path", work / "工具")
                click("KindPython")
                click("LayoutTool")
                apply("New")
                click("Manage")
                click("Pin")
                contains("Report", "工具")
            else:
                click("Manage")
                click("Next")
                contains("Path", str(root))
                contains("ProjectTitle", root.name)
                click("ListProjects")
                contains("Report", "工具")
                take("switch")
                click("Profile")
                contains("Report", "v1.0.7")
                for action in ("Pack", "Test"):
                    before = time.monotonic()
                    click(action)
                    contains("Status", "正在执行")
                    contains("Status", "发布成功", 150)
                    take(action)
                    print(action, time.monotonic() - before, flush=True)
                (report,) = (root / "build-release-windows").glob(
                    "test-*/result/status.json"
                )
                result = json.loads(report.read_bytes())
                assert result["version"] == "1.0.7" and len(result["runs"]) == 2
                for i, run in enumerate(result["runs"], 1):
                    folder = report.parent / f"run-{i}"
                    assert (folder / "data").is_dir() and not (
                        folder / "startup.log"
                    ).exists()
                    assert len(run["steps"]) == 5 and all(
                        step["status"] == "pass" for step in run["steps"]
                    )
                contains("Report", "第 2 轮")
                view.click(624, 420)
                time.sleep(0.12)
                view.press(win32con.VK_NEXT)
                time.sleep(0.2)
                take("scroll")
                click("Logs")
                contains("Report", "complete")
                take("log")
        view.close()
        assert proc.wait(8) == 0
print("total", time.monotonic() - start)
