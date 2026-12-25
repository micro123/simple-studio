"""Drive Studio and its D2/D3 fixtures on the Windows desktop."""

import ctypes
import re
import sys
import time
from pathlib import Path

import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
build, out = (Path(s).resolve() for s in sys.argv[1:3])
out.mkdir(parents=True, exist_ok=True)


def resize(view, w, h):
    window = view.window
    l, t, r, b = win32gui.GetWindowRect(window)
    _, _, cw, ch = win32gui.GetClientRect(window)
    win32gui.SetWindowPos(
        window,
        0,
        0,
        0,
        round(w * view.scale) + r - l - cw,
        round(h * view.scale) + b - t - ch,
        key.SWP_NOMOVE | key.SWP_NOACTIVATE | key.SWP_NOZORDER,
    )
    time.sleep(0.25)


def run(mode, light):
    folder = out / (mode + ("-day" if light else "-night"))
    folder.mkdir(exist_ok=True)
    log = folder / "studio.log"
    target = folder / "target.log"
    fixture = [build / f"studio-{mode}-target.exe"]
    if mode == "layout":
        fixture.append("--pick")
    args = [build / "simple-studio.exe", "-v", "-a", "studio." + mode]
    if light:
        args.append("--light")
    with launch(target, fixture) as (app, ready):
        ready('"frame":1' if mode == "layout" else "overlay=false")
        dest = View(app, "Studio " + mode + " fixture")
        if mode == "layout":
            resize(dest, 480, 560)
        with launch(log, args) as (studio, wait):
            wait("已读取 1 个窗口")
            ui = View(studio, "Simple Studio")
            time.sleep(0.4)

            def shot(name):
                time.sleep(0.28)
                capture(ui).save(folder / (name + ".png"))
                print(folder.name, name, flush=True)

            def compact(name):
                resize(ui, 850, 550)
                shot(name + "-compact")
                resize(ui, 1060, 810)

            def pick(x, y, node):
                ui.click(800, 112)
                wait("请在目标窗口点击控件")
                time.sleep(0.3)
                dest.click(x, y)
                wait(f"node={node} parent=")
                wait("已读取")
                time.sleep(0.2)

            def start():
                ui.press(key.VK_F9)
                wait("正在记录目标窗口输入")
                wait("input session=")

            def stop():
                ui.press(key.VK_F9)
                wait("已停止输入采集")
                return log.read_text(encoding="utf8").rsplit("输入追踪  ·  会话", 1)[-1]

            def trace():
                ui.press(key.VK_F8)
                wait("等待下一次布局")
                time.sleep(0.26)

            if mode == "layout":
                pick(185, 335, 11)
                trace()
                resize(dest, 480, 570)
                wait("trace=")
                wait("按 F5 返回最新快照")
                shot("viewport")
                ui.press(key.VK_LEFT)
                wait("panel=layout item=8/9")
                shot("measure")
                ui.click(820, 403)
                wait("panel=layout item=6/9")
                shot("mouse")
                ui.press(key.VK_LEFT)
                wait("panel=layout item=5/9 first=1")
                shot("previous")
                ui.press(key.VK_RIGHT)
                wait("panel=layout item=6/9 first=6")
                trace()
                dest.press(key.VK_F6)
                wait("trace=")
                wait("按 F5 返回最新快照")
                shot("scrolled")
                lines = log.read_text(encoding="utf8")
                widths = re.findall(
                    r"node=11 frame=\d+ 可用 116 dp +文字 ([0-9.]+) dp +字形裁剪 否 .*裁剪宽 (\d+) dp",
                    lines,
                )
                assert (
                    len(widths) == 2
                    and widths[0][0] == widths[1][0]
                    and [w for _, w in widths] == ["112", "144"]
                ), widths
                trace()
                dest.press(key.VK_F7)
                wait("控件已失效")
                shot("stale")
                ui.press(key.VK_F5)
                wait("原选择已失效")
                pick(185, 440, 14)
                trace()
                shot("waiting")
                ui.press(key.VK_F8)
                wait("已取消追踪")
                shot("cancelled")
                trace()
                resize(dest, 480, 560)
                wait("文字宽度超出可用空间")
                wait("按 F5 返回最新快照")
                assert "字形裁剪 是" in log.read_text(encoding="utf8")
                shot("long")
                compact("long")
                ui.press(key.VK_NEXT)
                shot("scroll")
                pick(60, 42, 2)
                trace()
                resize(dest, 480, 570)
                wait("采集 2 段文字")
                wait("按 F5 返回最新快照")
                assert "PRIVATE_CAPTION" not in log.read_text(encoding="utf8")
                shot("runs")
                start()
                assert "没有记录到控件交付" in stop()
                shot("empty")
                ui.press(key.VK_F10)
                wait("frame session=")
                resize(dest, 480, 560)
                ui.press(key.VK_F10)
                wait("已停止帧采集")
                shot("frames")
                trace()
                resize(dest, 480, 570)
                wait("panel=layout item=4/4")
                wait("按 F5 返回最新快照")
                shot("back-layout")
            else:
                pick(140, 88, 3)
                start()
                dest.press(key.VK_F6)
                ready("overlay=true")
                dest.click(140, 88)
                ready("cover=1")
                report = stop()
                assert "收到点击" in report and "save=" not in target.read_text()
                shot("covered")
                start()
                dest.click(140, 88)
                ready("inner=")
                time.sleep(0.2)
                pos = re.findall(r"inner=(\d+),(\d+)", target.read_text())[-1]
                dest.click(*map(int, pos))
                ready("inner-click")
                report = stop()
                assert "锚点所属浮层" in report and "命中点在绘制区域外" in report, (
                    report
                )
                shot("nested")
                ui.press(key.VK_NEXT)
                shot("clips")
                dest.press(key.VK_ESCAPE)
                time.sleep(0.2)
                dest.press(key.VK_ESCAPE)
                ready("overlay=false")
                dest.click(140, 88)
                ready("save=1")
                pick(140, 190, 5)
                start()
                x, y = win32gui.ClientToScreen(
                    dest.window, (round(140 * dest.scale), round(190 * dest.scale))
                )
                for expected in ("value=100 scroll=64", "value=100 scroll=32"):
                    win32gui.PostMessage(
                        dest.window,
                        key.WM_MOUSEWHEEL,
                        120 << 16,
                        (x & 65535) | ((y & 65535) << 16),
                    )
                    ready(expected)
                report = stop()
                assert (
                    "滚轮由 #4 接手，原目标 #5" in report
                    and report.count("滚轮位移") == 2
                )
                shot("wheel")
                ui.press(key.VK_LEFT)
                wait("panel=input item=1/3")
                shot("slider")
                ui.press(key.VK_RIGHT)
                wait("panel=input item=2/3")
                compact("wheel")
                start()
                dest.press(key.VK_F7)
                ready("running=true records=512")
                assert "不完整，丢失" in stop()
                shot("loss")
            ui.press(key.VK_F5)
            wait("已读取")
            shot("reset")
            ui.close()
            assert studio.wait(6) == 0
        dest.close()
        assert app.wait(6) == 0


for mode in sys.argv[3:] or ["layout", "input"]:
    for light in (False, True):
        run(mode, light)
