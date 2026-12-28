"""Exercise the design surface against disposable projects on a private X display."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
import signal
import tempfile
import time

from project_x11 import EXAMPLES, Window, configure_display, launch, wait_for


@contextmanager
def design(project, entry="Main.gui", *extra):
    cmd = [args.studio, "--verbose", "--project", project, "--entry", entry, *extra]
    if "--workspace" in extra and extra[-1].exists():
        cmd = [args.studio, "--verbose", *extra]
    elif args.light:
        cmd.append("--light")
    log = project / "session.log"
    with launch(cmd, log, env) as child:
        v = Window(child, log, env)
        v.key("shift+F9")
        v.expect("design=")
        # Wait for the first arranged preview, including on slower software displays.
        time.sleep(0.35)
        yield v


def drag(v, x, y, end_x, end_y, button=1):
    def move(a, b):
        return ("mousemove", "--window", v.id, round(a * v.scale), round(b * v.scale))

    v.xdo(
        *move(x, y),
        "mousedown",
        button,
        "sleep",
        0.12,
        *move((x + end_x) / 2, (y + end_y) / 2),
        "sleep",
        0.12,
        *move(end_x, end_y),
        "sleep",
        0.12,
        "mouseup",
        button,
    )


def layout(root):
    project = shutil.copytree(EXAMPLES / "editing", root / "设置页")
    page = project / "Main.gui"
    with design(project) as v:
        v.click(423, 468)
        v.key("ctrl+j")
        v.expect("源码补全    Padding")
        v.key("Escape")
        v.click(438, 112)
        v.expect("zoom=1.25")
        v.click(388, 195)
        v.expect("Button  Action")
        drag(v, 640, 230, 600, 180, 2)
        v.expect("view=56,76")
        v.click(480, 112)
        v.expect("zoom=0.")
        v.click(387, 112)
        v.expect("zoom=1 view=0,0")
        v.click(400, 205)
        drag(v, 472, 215, 514, 231)
        v.expect("Action    ·    174 × 44 dp")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.expect("640 × 103 dp")
        v.key("ctrl+y")
        v.expect("dirty=1")
        v.expect("Action    ·    174 × 44 dp")
        v.click(390, 163)
        v.expect("TextBlock  Heading")
        v.xdo("keydown", "Control_L")
        v.click(390, 205)
        v.xdo("keyup", "Control_L")
        v.expect("multi=2")
        v.key("Delete")
        v.expect("640 × 36 dp")
        v.key("ctrl+z")
        v.expect("Action    ·    174 × 44 dp")
        v.xdo("keydown", "Alt_L")
        drag(v, 332, 141, 955, 240)
        v.xdo("keyup", "Alt_L")
        v.expect("multi=2")
        v.click(267, 354)
        v.expect("640 × 36 dp")
        v.click(835, 72)
        v.expect("Action    ·    174 × 44 dp")
        v.click(400, 205)
        v.key("ctrl+c")
        v.expect("已复制 1 个控件")
        v.click(269, 324)
        v.expect("design=1 ")
        v.click(582, 112)
        v.expect("design=4 ")
        v.key("ctrl+z")
        v.expect("Action    ·    174 × 44 dp")
        v.click(400, 205)
        v.key("ctrl+d")
        v.expect("design=4 ")
        v.key("ctrl+z")
        v.expect("design=3 ")
        v.click(133, 151)
        v.click(132, 116)
        v.key("ctrl+a")
        v.xdo("type", "--delay", 65, "Panel")
        v.key("Down", "Return")
        v.click(120, 151)
        v.click(267, 116)
        v.expect("Panel  Panel1")
        v.key("ctrl+s")
        v.expect("已保存")
        v.close()
    text = page.read_text()
    assert (
        "Width: 174;" in text and "Height: 44;" in text and text.count("Button ") == 1
    )
    with design(project) as v:
        v.click(400, 205)
        v.expect("Action    ·    174 × 44 dp")
        drag(v, 400, 205, 410, 269)
        v.expect("dirty=1")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.key("ctrl+y")
        v.expect("dirty=1")
        drag(v, 183, 324, 392, 156)
        v.expect("Button  Button1")
        v.key("ctrl+s")
        v.expect("已保存")
        v.close()
    text = page.read_text()
    assert (
        text.index("Button Button1")
        < text.index("TextBlock Heading")
        < text.index("Panel Panel1")
        < text.index("Button Action")
    ), text
    with design(project) as v:
        v.click(389, 165)
        v.expect("Button  Button1")
        v.xdo("windowsize", v.id, round(920 * v.scale), round(560 * v.scale))
        time.sleep(0.3)
        v.click(882, 112)
        v.expect("预览变更")
        v.close()


def selection(root):
    project = shutil.copytree(EXAMPLES / "selection", root / "selection")
    page = project / "Main.gui"
    original = page.read_bytes()
    with design(project) as v:
        v.click(402, 172)
        v.expect("Button  Apply")
        v.key("F6")
        v.xdo("type", "--delay", 45, "fontsize")
        v.expect("命名样式 → 本地 20")
        v.click(835, 663)
        v.expect("已重置 FontSize")
        v.expect("2 处 · 主题 → 继承 → 命名样式 16")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.click(402, 172)
        v.expect("命名样式 → 本地 20")
        v.click(835, 663)
        v.expect("2 处 · 主题 → 继承 → 命名样式 16")
        v.click(776, 663)
        start = original.index(b"FontSize: 16")
        v.expect(f"range={start}-{start+8}")
        # Edit the shared value in the source editor, then inspect the same instance.
        v.key("Right", "Right", "Right", "Delete", "Delete", "1", "8")
        v.key("shift+F9")
        v.expect("design=")
        v.click(402, 172)
        v.expect("2 处 · 主题 → 继承 → 命名样式 18")
        v.xdo("keydown", "Control_L")
        v.click(395, 219)
        v.xdo("keyup", "Control_L")
        v.expect("multi=2")
        v.key("F6", "ctrl+a")
        v.xdo("type", "--delay", 45, "width")
        v.expect("Width   ·   混合值")
        v.key("F6")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "146")
        v.click(973, 663)
        v.expect("已应用 Width · 2 个控件")
        v.expect("146 × 40 dp")
        v.expect("multi=2")
        v.key("ctrl+z")
        v.click(395, 219)
        v.expect("120 × 40 dp")
        v.key("ctrl+y")
        v.click(395, 219)
        v.expect("146 × 40 dp")
        v.key("ctrl+s")
        v.expect("已保存")
        v.close()
    text = page.read_text()
    assert text.count("Width: 146;") == 2 and text.count("FontSize:") == 1
    assert "FontSize: 18;" in text and text.count('Style: "ActionStyle"') == 2
    with design(project) as v:
        v.click(402, 172)
        v.expect("146 × 40 dp")
        v.key("F6")
        v.xdo("type", "--delay", 45, "fontsize")
        v.expect("2 处 · 主题 → 继承 → 命名样式 18")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "foreground")
        v.expect("Foreground   ·   样式")
        v.click(1052, 515)
        v.key("Escape")
        v.click(950, 515)
        v.key("ctrl+a")
        v.xdo("type", "--delay", 55, "#ff8844")
        v.click(973, 663)
        v.expect("已应用 Foreground")
        v.expect("本地 #ff8844ff")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.close()


def bindings(root):
    project = shutil.copytree(EXAMPLES / "ledger", root / "ledger")
    # Both the canvas and the palette must work with no application code present.
    (project / "ledger.py").unlink()
    page = project / "Main.gui"
    with design(project) as v:
        v.click(513, 169)
        v.expect("TextBlock  Heading")
        v.key("F6")
        v.xdo("type", "--delay", 45, "text")
        v.expect("Text   ·   只读 绑定")
        v.click(951, 426)
        v.expect("数据绑定")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "script.message")
        v.expect("palette_bytes=14 selected=1")
        v.key("Return")
        v.expect("dirty=1")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.click(373, 210)
        v.expect("Button  Add")
        v.click(1001, 426)
        v.expect("事件")
        v.key("ctrl+a", *"query")
        v.expect("palette_bytes=5 selected=1")
        v.key("Return")
        # The next layout can replace the status message before presentation.
        # Verify the edit itself, then verify its inverse on disk.
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("dirty=0")
        assert "on Click { script.query() }" in next(
            line for line in page.read_text().splitlines() if "Button Add" in line
        )
        v.key("ctrl+z")
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("dirty=0")
        v.click(513, 169)
        v.click(1045, 426)
        v.expect("主题与资源")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "space")
        v.expect("palette_bytes=5 selected=1")
        v.key("Down", "Return")
        v.expect("JSON 值")
        v.key("ctrl+a", "1", "2")
        v.click(961, 689)
        v.expect("已保存共享资源")
        updated = json.loads((project / "theme.json").read_text())
        assert updated["light" if args.light else "dark"]["space"] == 12
        v.close()
    assert page.read_bytes() == (EXAMPLES / "ledger" / "Main.gui").read_bytes()
    edit = project / "Edit.gui"
    text = edit.read_text().replace(
        "Text: script.amount; CompleteOnEnter: true;", 'Text: "demo";'
    )
    text = text.replace("on EditCompleted { script.save(arg0) }", "")
    edit.write_text(text)
    with design(project, "Edit.gui") as v:
        v.click(430, 210)
        v.expect("TextBox  Amount")
        v.key("F6")
        v.xdo("type", "--delay", 45, "text")
        v.expect("Text   ·")
        v.click(951, 426)
        v.expect("数据绑定")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "EditCompleted")
        v.expect("palette_bytes=13 selected=1")
        v.key("Return")
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("dirty=0")
        saved = edit.read_text()
        assert "script.amount" in saved and "script.save(arg0)" in saved
        # Switching to one-way must remove the generated writeback in the same undo step.
        v.click(430, 210)
        v.click(951, 426)
        v.expect("数据绑定")
        v.key("ctrl+a")
        v.xdo("type", "--delay", 45, "script.message")
        v.expect("palette_bytes=14 selected=1")
        v.key("Return")
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("dirty=0")
        assert "script.save(" not in edit.read_text()
        v.close()


def resources(root):
    project = shutil.copytree(
        EXAMPLES / "properties",
        root / "resources",
        ignore=shutil.ignore_patterns("build-*"),
    )
    with design(project) as v:
        v.click(121, 203)
        v.expect("TextBlock  Title")
        v.key("F6")
        v.xdo("type", "--delay", 45, "text")
        v.expect("Text   ·   只读 绑定")
        v.click(835, 663)
        v.click(973, 663)
        v.click(121, 203)
        # A rejected edit need not publish another frame. Opening the palette
        # gives us the next observable document state.
        v.key("ctrl+r")
        v.expect("dirty=0")
        v.expect("资源与译文    ")
        v.key("Return")
        v.expect("panel=")
        v.close()


def components(root):
    project = shutil.copytree(EXAMPLES / "designer", root / "components")
    with design(project) as v:
        v.click(397, 156)
        v.expect('默认 "Playback"    覆盖 "General"')
        v.click(686, 112)
        v.expect("file=Caption.gui")
        v.click(438, 112)
        v.expect("zoom=1.25")
        v.key("alt+b")
        v.expect("file=Main.gui")
        v.expect('默认 "Playback"    覆盖 "General"')
        v.expect("zoom=1 view=0,0")
        v.click(534, 144)
        v.key("End", "Return")
        v.expect("修改共享定义")
        v.click(695, 146)
        v.key("ctrl+a")
        v.xdo("type", "--delay", 55, '"Music"')
        v.click(1044, 146)
        v.expect("file=Caption.gui")
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("已保存")
        v.key("alt+b")
        v.expect('默认 "Music"    覆盖 "General"')
        v.click(104, 286)
        v.expect('默认 "Music"    继承 "Music"')
        v.click(110, 151)
        drag(v, 386, 199, 790, 235)
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("已保存")
        v.close()
    text = (project / "Main.gui").read_text()
    assert text.index("Panel Playback") < text.index("Button Choose")


def extract(v, count):
    v.click(1040, 112)
    v.expect("预览变更")
    v.click(1040, 112)
    v.expect(f"{count} 个文件")
    v.key("ctrl+z")
    v.expect(f"{count-1} 个文件")
    v.key("ctrl+y")
    v.expect(f"{count} 个文件")


def recovery(root):
    project = shutil.copytree(EXAMPLES / "editing", root / "recovery")
    page, target = project / "Main.gui", project / "NewPart.gui"
    original = page.read_bytes()
    state = root / "example.workspace"
    backup = root / "example.workspace.recovery"
    with design(project, "Main.gui", "--workspace", state) as v:
        v.click(102, 324)
        v.click(109, 178)
        extract(v, 2)
        wait_for(
            v.process,
            lambda: backup.exists() and "extraction" in json.loads(backup.read_bytes()),
            v.log,
        )
        assert not target.exists() and page.read_bytes() == original
        assert json.loads(state.read_bytes())["favorites"] == ["Button"]
        v.process.kill()
    with design(project, "Main.gui", "--workspace", state) as v:
        v.expect("2 个文件")
        assert "已恢复未保存草稿" in v.log.read_text()
        page.write_bytes(original + b"// changed\n")
        v.key("ctrl+s")
        v.expect("检测到外部修改    Main.gui")
        assert not target.exists() and page.read_bytes().endswith(b"// changed\n")
        assert backup.exists()


def music(root):
    project = root / "播放器 设置"
    project.mkdir()
    for item in args.music_project.glob("*.gui"):
        shutil.copy2(item, project)
    page, parts, target = (
        project / "Settings.gui",
        project / "SettingsParts.gui",
        project / "NewPart.gui",
    )
    original, shared = page.read_bytes(), parts.read_bytes()
    with design(project, page.name, "--preview-host", args.music_host) as v:
        v.click(130, 151)
        v.key(*(["Down"] * 5))
        v.expect("SettingAction.caption")
        for default, value in [(False, "94"), (True, "84")]:
            v.click(433, 145)
            v.key("Home", "Down", "Down", "Down", "Return")
            v.expect(
                "SettingAction.width    默认 76    覆盖 " + ("94" if default else "80")
            )
            if default:
                v.click(531, 144)
                v.key("End", "Return")
                v.expect("修改共享定义")
            v.click(753, 147)
            v.key("ctrl+a", *value)
            v.click(1045, 146)
            v.expect("dirty=1")
            v.key("ctrl+s")
            v.expect("已保存")
        assert page.read_bytes() == original.replace(b"width: 80;", b"width: 94;", 1)
        assert parts.read_bytes() == shared.replace(b"width: 76,", b"width: 84,", 1)
        v.key("alt+b")
        v.expect("file=Settings.gui")
        v.click(135, 151)
        v.key("Home", *(["Down"] * 10))
        v.expect("design=11 ")
        before = page.read_bytes()
        extract(v, 4)
        v.key("F7")
        v.expect("预览已显示    Settings")
        pid = int(re.findall(r"preview_pid=(\d+)", v.log.read_text())[-1])
        os.kill(pid, signal.SIGKILL)
        v.expect("预览进程异常退出")
        assert not target.exists()
        target.write_bytes(b"// external\n")
        v.key("ctrl+s")
        v.expect("新组件未保存    NewPart.gui")
        assert target.read_bytes() == b"// external\n" and page.read_bytes() == before
        target.unlink()
        v.key("ctrl+s")
        v.expect("已保存")
        assert (
            b"component NewPart" in target.read_bytes()
            and b'tr("Output device")' in target.read_bytes()
        )
        assert page.read_bytes().startswith(b'import "NewPart.gui";')
        v.close()
    with design(project, page.name, "--preview-host", args.music_host) as v:
        v.key("F7")
        v.expect("预览已显示    Settings")
        v.key("shift+F7")
        v.expect("预览已停止")
        v.close()


def shell(root):
    project = root / "shell"
    project.mkdir()
    path = project / "Workbench.gui"
    for file in (EXAMPLES.parent / "ui").glob("Workbench.*"):
        shutil.copy2(file, project)
    with design(project, path.name) as v:
        v.click(100, 151)
        v.click(268, 116)
        v.expect("dirty=1")
        v.expect("Button  Button1")
        v.key("ctrl+z")
        v.expect("dirty=0")
        v.key("Home", "Down", "Down", "Down")
        v.expect("Grid  Shell")
        v.key("F7")
        v.expect("预览已显示")
        v.key("shift+F7")
        v.expect("预览已停止")
        v.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("studio", type=Path)
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--dpi", type=int, choices=(96, 192), default=96)
    parser.add_argument("--music-project", type=Path)
    parser.add_argument("--music-host", type=Path)
    cases = [layout, components, recovery, shell, resources, selection, bindings]
    parser.add_argument("--case", choices=[f.__name__ for f in cases + [music]])
    args = parser.parse_args()
    if args.music_project and args.music_host:
        cases.append(music)
    elif args.music_project or args.music_host or args.case == "music":
        parser.error("music requires --music-project and --music-host")
    configure_display(args.dpi)
    with tempfile.TemporaryDirectory(prefix="studio-m2-") as directory:
        env = dict(
            os.environ,
            TMPDIR=directory,
            XDG_RUNTIME_DIR=directory,
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            XMODIFIERS="@im=none",
            STUDIO_TEST_SCALE=str(args.dpi // 96),
        )
        env.pop("WAYLAND_DISPLAY", None)
        for case in cases:
            if not args.case or case.__name__ == args.case:
                print("X11", case.__name__, flush=True)
                case(Path(directory))
