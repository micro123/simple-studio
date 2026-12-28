"""Linux workbench regression on an isolated X display and disposable projects."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import tempfile
import time

from PIL import ImageGrab
from project_x11 import EXAMPLES, configure_display, wait_for, wait_for_plan, workbench
from script_x11 import close_window


def size(v, win):
    geometry = dict(
        line.split("=")
        for line in v.xdo("getwindowgeometry", "--shell", win).splitlines()
    )
    return int(geometry["WIDTH"]), int(geometry["HEIGHT"])


def paste(env, text):
    sp.run(
        ["xclip", "-selection", "clipboard", "-loops", "1"],
        input=text.encode(),
        env=env,
        stderr=sp.DEVNULL,
        check=True,
    )
    sp.run(["xdotool", "key", "--delay", "70", "ctrl+v"], env=env, check=True)


def submit_query(v, query):
    paste(v.env, query)
    v.expect(f"palette_bytes={len(query.encode())} selected=1")
    v.key("Return")


def choose(v, shortcut, title, query, result):
    v.key(shortcut)
    v.expect(title)
    submit_query(v, query)
    v.expect(result)


def commands(args, env, root):
    project = shutil.copytree(EXAMPLES / "project", root / "工作区")
    state = root / "test.workspace"
    with workbench(args, env, project, "--workspace", state) as v:
        choose(v, "ctrl+shift+p", "命令面板", "项目查找", "项目查找")
        submit_query(v, "FontSize")
        offset = (project / "Parts.gui").read_bytes().index(b"FontSize")
        v.expect(f"file=Parts.gui range={offset}-{offset + 8}")
        v.key("alt+b")
        v.expect("file=Main.gui")
        choose(v, "ctrl+p", "快速打开", "Parts", "file=Parts.gui")
        choose(v, "ctrl+shift+p", "命令面板", "固定或", "文档已固定")
        choose(v, "ctrl+shift+p", "命令面板", "向右拆分", "文档已拆分")
        choose(v, "ctrl+shift+p", "命令面板", "保存自定义一", "自定义一已保存")
        choose(v, "ctrl+shift+p", "命令面板", "移回主", "已移回主")
        v.close()
    saved = json.loads(state.read_bytes())
    assert saved["pinned"] == ["Parts.gui"]
    with workbench(args, env, project, "--workspace", state, reopen=True) as v:
        v.expect("已恢复工作区")
        choose(v, "ctrl+shift+p", "命令面板", "应用自定义一", "自定义一已应用")
        v.close()
    restored = json.loads(state.read_bytes())
    assert restored["pinned"] == saved["pinned"]
    assert restored["layout"] == saved["presets"]["自定义一"]["layout"]
    assert restored["layout"] != saved["layout"]


def library(args, env, root):
    project = shutil.copytree(EXAMPLES / "project", root / "组件库")
    page = project / "Main.gui"
    original = page.read_bytes()
    for key, title, query, token in [
        ("ctrl+alt+k", "项目组件", "插入", b"Heading"),
        ("ctrl+alt+l", "控件库", "TextBlock", b"TextBlock"),
    ]:
        with workbench(args, env, project) as v:
            choose(v, key, title, query, "dirty=1")
            v.key("ctrl+s")
            v.expect("已保存")
            assert page.read_bytes().count(token) > original.count(token)
            v.key("ctrl+z", "ctrl+s")
            v.expect("已保存")
            assert page.read_bytes() == original
            v.close()


def scenarios(args, env, root):
    project = shutil.copytree(EXAMPLES / "ledger", root / "数据")
    original = {f: f.read_bytes() for f in project.iterdir() if f.is_file()}
    with workbench(args, env, project) as v:
        v.key("shift+F9")
        v.expect("design=")

        def rendered():
            # Let the design surface finish arranging after switching samples.
            time.sleep(0.35)
            v.click(1045, 426)
            v.expect("主题与资源")
            submit_query(v, "交互状态预览")
            v.expect("预览已显示")
            win = v.xdo(
                "search", "--onlyvisible", "--name", "^Simple Studio - Preview / Main$"
            )
            width, height = size(v, win)
            v.xdo(
                "windowmove",
                win,
                0,
                0,
                "windowraise",
                win,
                "mousemove",
                width + 10,
                height + 10,
            )
            time.sleep(0.25)
            pixels = ImageGrab.grab(
                (0, 0, width, height), xdisplay=env["DISPLAY"]
            ).tobytes()
            v.key("shift+F7")
            v.expect("预览已停止")
            return pixels

        baseline = rendered()
        samples = set()
        for name in [
            "空列表",
            "超长文本",
            "滚动列表 50 行",
            "加载中",
            "读取失败",
            "恢复项目样本",
        ]:
            choose(v, "ctrl+alt+d", "设计数据", name, name)
            pixels = rendered()
            if name == "恢复项目样本":
                assert pixels == baseline
            else:
                assert pixels != baseline and pixels not in samples
                samples.add(pixels)
        v.close()
    assert all(f.read_bytes() == data for f, data in original.items())


def replace(args, env, root):
    project = shutil.copytree(EXAMPLES / "ledger", root / "替换")
    pages = [project / name for name in ("Main.gui", "Edit.gui")]

    def contents():
        return [page.read_bytes() for page in pages]

    before = contents()
    after = [
        source.replace(size, b"FontSize: 26")
        for source, size in zip(before, (b"FontSize: 23", b"FontSize: 22"))
    ]
    assert all(a != b for a, b in zip(before, after))
    with workbench(args, env, project) as v:
        v.key("ctrl+shift+h")
        v.expect("项目与源码工具")
        title = "^Simple Studio - Projects$"

        def find():
            return sp.run(
                ["xdotool", "search", "--onlyvisible", "--name", title],
                env=env,
                capture_output=True,
                text=True,
            ).stdout.strip()

        win = wait_for(v.process, find, v.log)
        v.xdo("windowmove", win, 0, 0, "windowraise", win, "windowfocus", win)
        # The project tool uses a separate window. Scale its 960 dp layout by its own geometry.
        scale = size(v, win)[0] / 960

        def click(x, y):
            v.xdo(
                "mousemove",
                "--window",
                win,
                round(x * scale),
                round(y * scale),
                "click",
                1,
            )

        time.sleep(0.35)
        for x, text in [(405, "(FontSize: )2[23]"), (751, r"\g<1>26")]:
            click(x, 335)
            paste(env, text)
        click(855, 380)
        wait_for_plan(v.process, env, v.log, scale)
        assert contents() == before
        click(882, 575)
        wait_for(v.process, lambda: contents() == after, v.log)
        # The files are replaced before the project center publishes its undo action.
        x, y = round(735 * scale), round(569 * scale)

        def undo_ready():
            pixel = ImageGrab.grab((x, y, x + 1, y + 1), xdisplay=env["DISPLAY"])
            return pixel.getpixel((0, 0)) in ((42, 53, 72), (229, 235, 245))

        wait_for(v.process, undo_ready, v.log)
        click(773, 575)
        wait_for(v.process, lambda: contents() == before, v.log)
        close_window(win)
        wait_for(v.process, lambda: not find(), v.log)
        v.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("studio", type=Path)
    parser.add_argument("--theme", choices=("light", "dark"), default="dark")
    parser.add_argument("--dpi", type=int, choices=(96, 192), default=96)
    parser.add_argument(
        "--case", choices=("commands", "library", "scenarios", "replace")
    )
    args = parser.parse_args()
    args.light = args.theme == "light"
    configure_display(args.dpi)
    with tempfile.TemporaryDirectory(prefix="studio-m32-") as directory:
        env = dict(
            os.environ,
            HOME=directory,
            XDG_RUNTIME_DIR=directory,
            XDG_CONFIG_HOME=directory + "/config",
            XDG_DATA_HOME=directory + "/data",
            XDG_STATE_HOME=directory + "/state",
            XDG_CACHE_HOME=directory + "/cache",
            XMODIFIERS="@im=none",
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            STUDIO_TEST_SCALE=str(args.dpi // 96),
        )
        env.pop("WAYLAND_DISPLAY", None)
        for case in (commands, library, scenarios, replace):
            if not args.case or args.case == case.__name__:
                print("X11", case.__name__, flush=True)
                case(args, env, Path(directory))
