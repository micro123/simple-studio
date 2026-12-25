"""Measure native frame and input tracing in a live Windows session."""

import ctypes
from pathlib import Path
import re
import sys
import time

import win32con as key
import win32gui
import win32process

from project_navigation_win32 import View, capture, launch


def exercise(studio, fixture, output, light):
    theme = "light" if light else "dark"
    frames = output / f"target-{theme}.log"
    log = output / f"studio-{theme}.log"
    args = [studio, "-a", "studio.frame", "-v"]
    if light:
        args.append("--light")
    with launch(frames, [fixture]) as (target, ready):
        ready("frame=")
        app = View(target, "Studio frame fixture")
        with launch(log, args) as (process, wait):
            wait("已读取 1 个窗口")
            ui = View(process, "Simple Studio")
            time.sleep(0.35)

            def shot(name):
                time.sleep(0.25)
                capture(ui).save(output / f"{name}-{theme}.png")

            def start(mouse=False):
                if mouse:
                    ui.click(556, 35)
                else:
                    ui.press(key.VK_F10)
                wait("正在采集目标窗口的提交帧与输入交付")
                wait("frame session=")

            def stop():
                ui.press(key.VK_F10)
                wait("已停止帧采集")
                return log.read_text(encoding="utf8").rsplit("帧分析  ·  ", 1)[1]

            def batch(number):
                app.press(key.VK_F6)
                ready(f"done={number}")
                rows = re.findall(
                    rf"frame=(\d+) batch={number} ns=(\d+) record=(\d+) pixels=(\d+) layouts=(\d+)",
                    frames.read_text(),
                )
                assert len(rows) == 30 and all(int(row[3]) == 0 for row in rows), rows
                times = sorted(int(row[1]) for row in rows)
                rss = (
                    win32process.GetProcessMemoryInfo(int(target._handle))[
                        "WorkingSetSize"
                    ]
                    // 1024
                )
                return [times[14], times[28], times[-1], rss]

            start(True)
            shot("recording")
            assert "采集期间没有成功提交帧" in stop()
            off = batch(1)
            start()
            on = batch(2)
            app.click(103, 41)
            time.sleep(0.25)
            report = stop()
            slow = re.findall(
                r"frame=(\d+) batch=0 ns=\d+ record=(\d{8,})", frames.read_text()
            )[-1]
            assert int(slow[1]) >= 22000000 and f"帧 #{slow[0]} " in report, report
            assert f"录制  {int(slow[1]) / 1e6:.3f}" in report, report
            assert re.search(r"按下 .*Pulse  #2  已消费", report), report
            assert all(
                x in report
                for x in (
                    "实际布局  1 次",
                    "排列边界",
                    "#3    布局 0    重绘 2",
                    "#2    布局 1",
                    "同帧合并 2 次",
                    "最慢",
                )
            ), report
            shot("slow")
            ui.click(640, 345)  # Time line
            wait("帧分析  ·  ")
            wait("提交前输入")
            ui.click(927, 390)  # Next
            wait("帧分析  ·  ")
            ui.click(650, 390)  # Previous
            wait("帧分析  ·  ")
            wait("提交前输入")
            ui.click(785, 390)
            wait(f"帧 #{slow[0]} ")
            wait("已消费")
            after = batch(3)
            print(
                theme, "P50/P95/max (ns), working set (KiB)", off, on, after, flush=True
            )
            win32gui.SetWindowPos(
                ui.window,
                0,
                0,
                0,
                round(850 * ui.scale),
                round(550 * ui.scale),
                key.SWP_NOMOVE | key.SWP_NOZORDER | key.SWP_NOACTIVATE,
            )
            shot("compact")
            ui.press(key.VK_NEXT)
            shot("scroll")

            start()
            app.press(key.VK_F8)
            ready("done=4")
            point = round(94 * app.scale) | (round(105 * app.scale) << 16)
            for _ in range(300):
                win32gui.PostMessage(
                    app.window, key.WM_RBUTTONDOWN, key.MK_RBUTTON, point
                )
                win32gui.PostMessage(app.window, key.WM_RBUTTONUP, 0, point)
            time.sleep(0.8)
            report = stop()
            assert re.search(r"120 帧.*\n不完整，丢失 [1-9]\d* 帧", report), report
            assert re.search(r"输入不完整，丢失 [1-9]\d* 条交付", report), report
            shot("loss")
            ui.press(key.VK_F9)
            wait("input session=")
            ui.press(key.VK_F9)
            wait("已停止输入采集")
            app.press(key.VK_F5)
            ready("local started")
            ui.press(key.VK_F10)
            wait("输入追踪不可用")
            app.press(key.VK_F7)
            time.sleep(0.2)
            assert "输入追踪不可用，无法关联" in stop()
            app.press(key.VK_F5)
            ready("local stopped")
            ui.close()
            assert process.wait(6) == 0
        app.close()
        assert target.wait(6) == 0


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, fixture, output = (Path(p).resolve() for p in sys.argv[1:])
    output.mkdir(parents=True, exist_ok=True)
    for light in (False, True):
        exercise(studio, fixture, output, light)
    print("Frame and input correlation, history loss and independent ownership passed")
