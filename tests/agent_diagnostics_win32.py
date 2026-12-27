"""Query real observations. Only the test operator drives commands and changes fixtures."""

import ctypes
import json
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
from project_selection_win32 import type_text

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build, out = (Path(p).resolve() for p in sys.argv[1:3])
out.mkdir(parents=True)
os.environ.update(
    XDG_STATE_HOME=str(out / "state"),
    XDG_DATA_HOME=str(out / "data"),
    STUDIO_BUILD=str(build),
    OPENAI_API_KEY="fixture",
    OPENAI_BASE_URL="http://127.0.0.1:1/v1",
)
exe = build / "simple-studio.exe"


def diagnose(question, *topics):
    return qa.ask(
        root,
        question,
        [("studio_diagnose", {"topic": t}) for t in topics],
        diagnose=True,
        inspect=False,
    )


def command(text, result):
    time.sleep(0.3)
    v.click(26, 429)
    wait("命令面板")
    time.sleep(0.25)
    type_text(v, text)
    wait(f"palette_bytes={len(text.encode())} selected=1")
    v.press(key.VK_RETURN)
    wait(result)
    time.sleep(0.32)


def action(text):
    v.click(607, 495)
    time.sleep(0.2)
    ctrl(v, "A")
    type_text(v, text)
    time.sleep(0.25)
    v.click(630, 457)


def shot(name):
    time.sleep(0.35)
    capture(v).save(out / (name + ".png"))


with ThreadingHTTPServer(("127.0.0.1", 0), qa.Provider) as qa.server:
    threading.Thread(target=qa.server.serve_forever, daemon=True).start()
    for lang, source in [("python", "books.py"), ("lua", "books.lua")]:
        root = out / lang
        subprocess.run(
            [
                qa.python,
                "-B",
                qa.kit / "tools/studio_project.py",
                "new",
                root,
                lang,
                "ledger",
                "--apply",
            ],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        lines = (root / source).read_text(encoding="utf8").splitlines()
        stop = next(
            i + 2
            for i, line in enumerate(lines)
            if "def add(self)" in line or "function Books.actions:add()" in line
        )
        exception = next(
            i + 1
            for i, line in enumerate(lines)
            if "exec(compile(source" in line
            or "local candidate = assert(load(source" in line
        )
        with launch(
            out / (lang + ".log"),
            [exe, "--project", root, "--entry", "Main.gui", "--verbose"],
        ) as (process, wait):
            wait("file=Main.gui")
            v = View(process, "Simple Studio - Project")
            command("动作调试", "构建、输出与动作调试")
            action(f"add {stop} [] | self.draft,self.window")
            wait(f"暂停    {source}:{stop}")
            shot(lang + "-break")
            debug, problems = diagnose(
                "停在哪个动作？监视值和堆栈是什么？", "console", "problems"
            )
            assert debug["report"]["paused"] and all(
                x in str(debug) for x in ["变量", "堆栈", "self.draft", source]
            )
            assert str(stop) in str(debug) and problems["report"] == []
            point = round(664 * v.scale) | (round(563 * v.scale) << 16)
            for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
                win32gui.PostMessage(
                    v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
                )
            shot(lang + "-menu")
            v.press(key.VK_ESCAPE)
            time.sleep(0.2)
            v.click(815, 457)
            wait("动作执行完成")
            action(f'reload_rules {exception} ["?"] | source')
            wait(f"暂停    {source}:{exception}")
            v.click(815, 457)
            reason = "LuaError" if lang == "lua" else "SyntaxError"
            wait(reason)
            shot(lang + "-exception")
            error, issues = diagnose(
                "热加载失败的原因与位置是什么？", "console", "problems"
            )
            assert reason in str(issues), issues
            assert reason in str(error) and source in str(error)
            v.click(914, 457)
            wait("动作调试已停止")
            v.click(607, 495)
            time.sleep(0.22)
            ctrl(v, "A")
            type_text(v, "Summary")
            command("运行取样", "运行取样完成")
            shot(lang + "-sample")
            sample, release = diagnose(
                "实际运行取样显示什么？当前可以发布吗？", "console", "release"
            )
            assert "Summary" in str(sample) and release["issues"] == [], (
                sample,
                release,
            )
            if lang == "python":
                (root / "rules.py").unlink()
                v.click(532, 457)
                wait("构建失败")
                shot("failed")
                report, release = diagnose(
                    "构建为何失败，发布清单是否齐全？", "console", "release"
                )
                assert "rules.py" in str(report) and "rules.py" in str(
                    release["issues"]
                ), (report, release)
            v.close()
            assert process.wait(6) == 0

    for n, arg in enumerate(sys.argv[3:]):
        profile = json.loads(Path(arg).read_bytes())
        env = profile["environment"]
        music = "SIMPLE_MUSIC_TESTING" in env
        if music:
            assert all(
                env["SIMPLE_MUSIC_" + k] == "1"
                for k in ("TESTING", "SILENT", "NATIVE_AUTOMATION")
            )
            root = shutil.copytree(env["SIMPLE_MUSIC_TEST_GUI_ROOT"], out / "player")
            env.update(
                SIMPLE_MUSIC_TEST_GUI_ROOT=str(root),
                SIMPLE_MUSIC_TEST_DATA=str(out / "player-data"),
            )
            entry = "Settings.gui"
        else:
            root = shutil.copytree(qa.kit / "examples/run-project", out / "candidate")
            entry = "Main.gui"
        candidate = out / f"candidate{n}.json"
        candidate.write_text(json.dumps(profile))
        with launch(
            out / f"candidate{n}.log",
            [
                exe,
                "--project",
                root,
                "--entry",
                entry,
                "--candidate",
                candidate,
                "--verbose",
            ],
        ) as (process, wait):
            wait("run=构建并启动")
            v = View(process, "Simple Studio - Project")
            v.press(key.VK_F11)
            wait("调试已连接", "已读取 1 个窗口")
            shot(f"inspector{n}")
            point = round(820 * v.scale) | (round(332 * v.scale) << 16)
            for msg in (key.WM_MOUSEMOVE, key.WM_RBUTTONDOWN, key.WM_RBUTTONUP):
                win32gui.PostMessage(
                    v.window, msg, 2 if msg == key.WM_RBUTTONDOWN else 0, point
                )
            shot(f"inspector-menu{n}")
            v.press(key.VK_ESCAPE)
            time.sleep(0.2)
            run, build_state = diagnose(
                "检查的是哪个窗口和控件？当前构建版本是什么？", "runtime", "build"
            )
            assert (
                run["report"]["selected"]["layout"]
                and run["report"]["sequence"]
                and run["report"]["nodeCount"] > 1
            )
            assert build_state["report"]["candidate"]["running"] and "SDK" in str(
                build_state
            )
            v.command("stop_run")
            wait("候选已停止")
            (run,) = diagnose("停止候选后还有运行时取样吗？", "runtime")
            assert not run["available"] and "report" not in run
            v.close()
            assert process.wait(6) == 0
    qa.server.shutdown()
print("Diagnostics passed")
