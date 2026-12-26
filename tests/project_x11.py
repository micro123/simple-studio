"""Run Studio's project workflow on a private X11 display, also from a relocated install."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import time
from contextlib import contextmanager

from PIL import ImageGrab
from layout_baseline import launch, wait_for
from x11_matrix import configure_display

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


def wait_for_plan(process, env, log, scale=1):
    # In the project center at (0, 0), Apply changes from transparent to
    # Primary only after the asynchronous preview is available.
    x, y = round(847 * scale), round(569 * scale)

    def ready():
        pixel = ImageGrab.grab((x, y, x + 1, y + 1), xdisplay=env["DISPLAY"])
        return pixel.getpixel((0, 0)) == (50, 101, 215)

    wait_for(process, ready, log)


class Window:
    def __init__(self, process, log, env):
        self.process, self.log, self.env = process, log, env
        self.offset = 0
        self.expect("frame=")
        self.first_frame = time.monotonic()
        self.id = self.xdo(
            "search", "--onlyvisible", "--name", "^Simple Studio - Project$"
        ).splitlines()[-1]
        self.xdo(
            "windowmove", self.id, 0, 0, "windowraise", self.id, "windowfocus", self.id
        )
        size = self.xdo("getwindowgeometry", "--shell", self.id)
        self.scale = int(re.search(r"WIDTH=(\d+)", size)[1]) / 1080
        assert self.scale == int(self.env.get("STUDIO_TEST_SCALE", "1")), size

    def expect(self, text, timeout=12):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and self.process.poll() is None:
            data = self.log.read_bytes()
            pos = data.find(text.encode(), self.offset)
            if pos >= 0:
                self.offset = pos + len(text.encode())
                return
            time.sleep(0.025)
        raise AssertionError(
            f"Missing {text!r} (exit {self.process.poll()})\n{self.log.read_text()[-1300:]}"
        )

    def xdo(self, *args):
        return sp.check_output(
            ["xdotool", *map(str, args)], env=self.env, text=True, timeout=8
        ).strip()

    def key(self, *keys):
        self.xdo(
            "windowraise", self.id, "windowfocus", self.id, "key", "--delay", 65, *keys
        )

    def click(self, x, y):
        self.xdo(
            "windowraise",
            self.id,
            "windowfocus",
            self.id,
            "mousemove",
            "--window",
            self.id,
            round(x * self.scale),
            round(y * self.scale),
            "click",
            1,
        )

    def close(self):
        self.key("ctrl+q")
        assert self.process.wait(timeout=8) == 0


@contextmanager
def workbench(args, env, project, *extra, reopen=False):
    log = project / "session.log"
    command = [args.studio, "--verbose", *extra]
    if not reopen:
        command += ["--project", project, "--entry", "Main.gui"]
    if args.light:
        command.append("--light")
    with launch(command, log, env) as child:
        yield Window(child, log, env)


def editing(args, env, root):
    project = shutil.copytree(EXAMPLES / "editing", root / "编辑 项目")
    page = project / "Main.gui"
    original = page.read_bytes()
    page.write_bytes(original.replace(b"FontSize: 20", b'FontSize: "large"'))
    with workbench(args, env, project) as v:
        v.key("F8")
        v.expect("属性值无效")
        v.key("F9")
        v.expect("panel=TextBlock.FontSize")
        v.click(857, 654)
        v.key("ctrl+a", "2", "0")
        v.click(1044, 654)
        v.expect("dirty=1")
        v.key("ctrl+s")
        v.expect("已保存")
        assert page.read_bytes() == original
        v.key("F9", "shift+F9")
        v.expect("设计模式")
        v.click(110, 152)
        v.expect("设计    Panel")
        v.click(268, 116)
        v.expect("Button  Button1    ·    ")
        v.click(836, 72)
        v.expect("dirty=0")
        v.close()


def recovery(args, env, root):
    project = shutil.copytree(EXAMPLES / "project", root / "工作区 示例")
    workspace = project / "测试.workspace"
    backup = Path(str(workspace) + ".recovery")
    page = project / "Parts.gui"
    original = page.read_bytes()
    with workbench(args, env, project, "--workspace", workspace) as v:
        v.click(108, 138)
        v.key("F6", "End", "F12")
        v.expect("file=Parts.gui range=10-17")
        v.close()
    layout = json.loads(workspace.read_bytes())["layout"]
    with workbench(args, env, project, "--workspace", workspace, reopen=True) as v:
        v.expect("file=Parts.gui range=10-17")
        v.expect("已恢复工作区")
        v.key("ctrl+Home")
        text = "// 中文剪贴板\n"
        sp.run(
            ["xclip", "-selection", "clipboard", "-loops", "1"],
            input=text.encode(),
            env=env,
            check=True,
            stderr=sp.DEVNULL,
        )
        v.key("ctrl+v")
        v.expect("dirty=1")
        wait_for(v.process, backup.exists, v.log)
        draft = text.encode() + original
        assert (
            json.loads(backup.read_bytes())["drafts"]["Parts.gui"]["text"].encode()
            == draft
        )
        assert original == page.read_bytes()
        v.process.kill()
        v.process.wait(timeout=5)
    assert json.loads(workspace.read_bytes())["layout"] == layout
    assert text.strip().encode() not in workspace.read_bytes()
    with workbench(args, env, project, "--workspace", workspace, reopen=True) as v:
        v.expect("file=Parts.gui")
        v.expect("dirty=1")
        v.expect("已恢复未保存草稿")
        assert "preview_pid=" not in v.log.read_text()
        v.key("F7")
        v.expect("预览已显示")
        pid = int(re.findall(r"preview_pid=(\d+)", v.log.read_text())[-1])
        os.kill(pid, signal.SIGKILL)
        v.expect("预览进程异常退出")
        v.key("F7")
        v.expect("预览已显示")
        v.key("shift+F7")
        v.expect("预览已停止")
        page.write_bytes(original + b"\n// external\n")
        v.key("ctrl+s")
        v.expect("检测到外部修改")
        assert page.read_bytes().endswith(b"// external\n")
        v.process.kill()
        v.process.wait(timeout=5)
    previous = backup.read_bytes()
    with workbench(args, env, project, "--workspace", workspace, reopen=True) as v:
        v.expect("草稿恢复冲突")
        v.close()
    assert backup.read_bytes() == previous
    page.write_bytes(original)
    with workbench(args, env, project, "--workspace", workspace, reopen=True) as v:
        v.expect("已恢复未保存草稿")
        v.key("ctrl+s")
        v.expect("已保存")
        assert not backup.exists()
        v.click(440, 150)
        v.key("ctrl+Home", "x")
        v.expect("dirty=1")
        wait_for(v.process, backup.exists, v.log)
        v.key("ctrl+w")
        v.expect("放弃并关闭")
        v.key("shift+Tab", "Return")
        v.expect("tabs=1")
        assert not backup.exists()
        v.close()
    assert page.read_bytes() == draft and not backup.exists()


def resources(args, env, root):
    project = shutil.copytree(
        EXAMPLES / "properties",
        root / "资源 示例",
        ignore=shutil.ignore_patterns("build-*"),
    )
    with workbench(args, env, project) as v:
        v.key("ctrl+F10")
        v.expect("翻译已编译")
        assert (project / "build-studio-i18n/Main.catalog.json").is_file()
        for key, lang in [("F7", "zh-CN"), ("F10", "en")]:
            v.key(key)
            v.expect("预览已显示")
            v.expect("dp  " + lang)
            v.key("shift+F7")
            v.expect("预览已停止")
        v.close()


def run(args, env, root):
    project = shutil.copytree(EXAMPLES / "run-project", root / "运行 项目")
    config = json.loads(args.profile.read_bytes())
    candidate = root / "run.json"
    script = root / "test.py"
    original = Path(config["test"]).read_bytes()
    script.write_bytes(original.replace(b'"45"', b'"40"'))
    config["test"] = str(script)
    candidate.write_text(json.dumps(config))
    with workbench(args, env, project, "--candidate", candidate) as v:
        v.key("F11")
        v.expect("调试已连接", 60)
        v.key("shift+F11")
        v.expect("候选已停止")
        v.key("F2")
        v.expect("Mixer.gui:5:9", 60)
        v.key("shift+F11")
        v.expect("候选已停止")
        script.write_bytes(original)
        v.key("F2")
        v.expect("回归通过    5 步", 60)
        v.key("shift+F11")
        v.expect("候选已停止")
        v.close()


def visual(args, env, root):
    project = shutil.copytree(EXAMPLES / "run-project", root / "视觉 项目")
    page = root / "quality.gui"
    plan = root / "quality.json"
    baseline = root / "reference"
    shutil.copy(EXAMPLES / plan.name, plan)
    shutil.copy(EXAMPLES / page.name, page)
    config = json.loads(args.profile.read_bytes())
    # Only the visual command is invoked. Its output belongs to this private build directory.
    config.update(
        build=str(root), visual={"plan": plan.name, "baseline": baseline.name}
    )
    candidate = root / "visual.json"
    candidate.write_text(json.dumps(config))
    cmd = [args.studio, "--preview", plan, "--snapshot-only", "--snapshot", baseline]
    sp.run(cmd, env=env, check=True, capture_output=True, timeout=25)
    before = {f.name: f.read_bytes() for f in baseline.iterdir()}
    assert len(before) == 9
    assert sp.run(cmd, env=env, capture_output=True, timeout=15).returncode == 1
    with workbench(args, env, project, "--candidate", candidate) as v:
        original = page.read_text()
        page.write_text(original.replace("FontSize: 22", "FontSize: 18"))
        v.key("shift+F2")
        v.expect("一致 0    差异 8    待复核 0", 25)
        v.expect("差异图")
        page.write_text(original)
        v.key("shift+F2")
        v.expect("一致 8    差异 0    待复核 0", 25)
        v.close()
    assert before == {f.name: f.read_bytes() for f in baseline.iterdir()}


def ime(args, env, root):
    # The Fcitx process, input-method profile and session bus are all private.
    project = shutil.copytree(EXAMPLES / "editing", root / "输入法 测试")
    page = project / "Main.gui"
    page.write_bytes(b"// " + b"\n" + page.read_bytes())
    env = dict(
        env, XMODIFIERS="@im=fcitx", LANG="C.UTF-8", LC_CTYPE="C.UTF-8", HOME=str(root)
    )
    for name in ("CONFIG", "DATA", "CACHE"):
        env[f"XDG_{name}_HOME"] = str(root / name)
    config = root / "CONFIG/fcitx5"
    (config / "conf").mkdir(parents=True)
    (config / "conf/xim.conf").write_text("UseOnTheSpot=True\n")
    (config / "profile").write_text(
        "[Groups/0]\nName=Studio\nDefault Layout=us\nDefaultIM=rime\n\n"
        "[Groups/0/Items/0]\nName=keyboard-us\n\n[Groups/0/Items/1]\nName=rime\n\n[GroupOrder]\n0=Studio\n"
    )
    rime = root / "DATA/fcitx5/rime"
    rime.mkdir(parents=True)
    (rime / "default.custom.yaml").write_text(
        "patch:\n  schema_list:\n    - schema: luna_pinyin\n"
    )
    log = root / "fcitx.log"
    with launch(
        [
            "fcitx5",
            "-D",
            "--disable=all",
            "--enable=xcb,xim,dbus,rime,classicui,keyboard",
            "--verbose=xim=5",
        ],
        log,
        env,
    ) as im:

        def ready():
            return b"fcitx" in sp.check_output(
                ["xprop", "-root", "XIM_SERVERS"], env=env
            )

        wait_for(im, ready, log)
        with workbench(args, env, project) as v:
            v.click(450, 150)
            v.key("ctrl+Home", "End")
            sp.run(["fcitx5-remote", "-o"], env=env, check=True)

            def active():
                return (
                    sp.check_output(["fcitx5-remote", "-n"], env=env).strip() == b"rime"
                )

            wait_for(im, active, log)
            deadline = time.monotonic() + 35
            while not (rime / "user.yaml").exists():
                if time.monotonic() > deadline:
                    raise RuntimeError(log.read_text()[-1600:])
                time.sleep(0.1)
            time.sleep(0.25)
            v.xdo("type", "--delay", 110, "nihao")
            assert "dirty=1" not in v.log.read_text(), "preedit changed the document"
            v.xdo("key", "space")
            v.expect("dirty=1")
            sp.run(["fcitx5-remote", "-c"], env=env, check=True)
            v.key("ctrl+s")
            v.expect("已保存")
            assert "XIM commit: 你好" in log.read_text()
            assert (
                page.read_text().splitlines()[0].strip() == "// 你好"
            ), page.read_text()[:30]
            v.close()


def field_pages(args, env, root):
    project = root / "控件分页"
    project.mkdir()
    rows = [f'    TextBlock T{i} {{ Text: "Row {i}"; }}' for i in range(260)]
    # The root and T0 through T252 fill the first page.
    rows[253] = '    TextBlock T253 { FontSize: "bad"; }'
    source = "component Main { Panel Root { Gap: 0;\n" + "\n".join(rows) + "\n} }\n"
    page = project / "Main.gui"
    page.write_text(source)
    with workbench(args, env, project) as v:
        v.key("F8")
        v.expect("属性值无效")
        v.key("F9")
        v.expect("panel=TextBlock.FontSize")
        for key, name in (("Home", "T252"), ("End", "T253")):
            v.key("F4", key, "Return")
            start = source.index(name)
            v.expect(f"range={start}-{start + len(name)}")
            v.expect("panel=" + name)
        v.close()
    assert page.read_text() == source


def large(args, env, root):
    project = root / "大型 项目"
    project.mkdir()
    imports = []
    for i in range(64):
        name = f"Part{i}"
        imports.append(f'import "{name}.gui";')
        rows = "".join(
            f'    TextBlock T{j} {{ Text: "Row {j}"; }}\n' for j in range(64)
        )
        (project / f"{name}.gui").write_text(
            f"component {name} {{ Panel {{\n{rows}}} }}\n"
        )
    (project / "Main.gui").write_text(
        "\n".join(imports) + "\ncomponent Main { Panel {} }\n"
    )
    for attempt in (1, 2):
        start = time.monotonic()
        with workbench(args, env, project) as v:
            opened = v.first_frame
            selected = time.monotonic()
            v.xdo(
                "mousemove",
                "--window",
                v.id,
                round(130 * v.scale),
                round(165 * v.scale),
                "mousedown",
                1,
                "mouseup",
                1,
            )
            v.expect("file=Part0.gui")
            displayed = time.monotonic()
            rss = re.search(
                r"VmRSS:\s+(\d+)", Path(f"/proc/{v.process.pid}/status").read_text()
            )[1]
            index = re.search(r"index_files=65 index_us=(\d+)", v.log.read_text())[1]
            print(
                f"open {attempt}: {(opened-start)*1000:.1f} ms, index {int(index)/1000:.1f} ms, "
                f"RSS {rss} KiB, select {(displayed-selected)*1000:.1f} ms",
                flush=True,
            )
            v.close()


def check_install(studio, env):
    bindir = studio.parent
    for name in ("Workbench.gui", "Studio.png", "StudioIcons.ttf"):
        assert (bindir / "ui" / name).read_bytes() == (
            EXAMPLES.parent / "ui" / name
        ).read_bytes()
    local = {lib.name: lib.resolve() for lib in bindir.parent.glob("lib*/*.so")}
    assert {
        "libcore.so",
        "libnative_gui.so",
        "libcanvas_support.so",
        "libnode_graph_support.so",
        "libsimple_avoid.so",
    } <= local.keys()
    for name in ("simple-studio", "simple-studio-preview", "simple-i18n"):
        binary = bindir / name
        assert binary.resolve().parent == bindir, binary
        mapped = sp.check_output(["ldd", binary], env=env, text=True)
        assert "not found" not in mapped, mapped
        for lib, path in re.findall(r"^\s*(\S+) => (.+?) \(0x", mapped, re.M):
            if lib in local:
                assert Path(path).resolve() == local[lib], (name, path)
    print("Installed tools, shared libraries and UI verified", flush=True)


if __name__ == "__main__":
    cases = [editing, recovery, resources, run, visual, field_pages, large]
    parser = argparse.ArgumentParser()
    parser.add_argument("studio", type=lambda p: Path(p).resolve())
    parser.add_argument("profile", type=lambda p: Path(p).resolve())
    parser.add_argument("--case", choices=[c.__name__ for c in cases] + ["ime"])
    parser.add_argument("--dpi", type=int, choices=(96, 192), default=96)
    parser.add_argument("--light", action="store_true")
    parser.add_argument("--installed", action="store_true")
    parser.add_argument("--private-bus", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.case == "ime":
        cases = [ime]
    # The application ID and endpoint must fit in sockaddr_un even with a long build path.
    with tempfile.TemporaryDirectory(prefix="studio-x11-", dir="/tmp") as directory:
        root = Path(directory)
        env = dict(
            os.environ,
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            XDG_SESSION_TYPE="x11",
            XDG_RUNTIME_DIR=directory,
            XMODIFIERS="@im=none",
            TMPDIR=directory,
        )
        for name in (
            "WAYLAND_DISPLAY",
            "WAYLAND_SOCKET",
            "LD_LIBRARY_PATH",
            "STUDIO_I18N",
        ):
            env.pop(name, None)
        if args.case == "ime" and not args.private_bus:
            env.update(
                HOME=directory,
                XDG_CONFIG_HOME=directory + "/config",
                XDG_DATA_HOME=directory + "/data",
                XDG_CACHE_HOME=directory + "/cache",
                GIO_USE_VFS="local",
            )
            bus = root / "session.conf"
            bus.write_text(
                "<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>"
                '<policy context="default"><allow send_destination="*"/>'
                '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>'
            )
            sys.exit(
                sp.call(
                    [
                        "dbus-run-session",
                        "--config-file=" + str(bus),
                        "--",
                        sys.executable,
                        "-B",
                        *sys.argv,
                        "--private-bus",
                    ],
                    env=env,
                )
            )
        env["STUDIO_TEST_SCALE"] = str(args.dpi // 96)
        configure_display(args.dpi)
        empty = root / "empty"
        empty.mkdir()
        previous = Path.cwd()
        try:
            os.chdir(empty)
            if args.installed:
                check_install(args.studio, env)
            for case in cases:
                if not args.case or case.__name__ == args.case:
                    print("X11", case.__name__, flush=True)
                    case(args, env, root)
            assert not list(empty.iterdir()), list(empty.iterdir())
        finally:
            os.chdir(previous)
