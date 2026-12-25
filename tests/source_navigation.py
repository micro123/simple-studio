"""Exercise runtime source checks and confirmed writes on an isolated X11 display."""

from contextlib import contextmanager
import os
from pathlib import Path
import subprocess
import tempfile
import time

from layout_baseline import launch, wait_for
from x11_matrix import parse_args


def page(value):
    return (
        "// 保留注释及换行\r\ncomponent Main {\r\n"
        f'    Button Action {{ Width: {value}; Height: 44; Text: "Apply"; }}\r\n'
        "}\r\n"
    ).encode()


def exercise(args, project):
    source = project / "Main.gui"
    source.write_bytes(page(144))
    scale = args.scale

    def xdo(*command):
        return subprocess.check_output(
            ["xdotool", *map(str, command)], text=True
        ).strip()

    def move(x, y):
        xdo("mousemove", "--window", window, x * scale, y * scale)

    def shot(name):
        if args.output:
            args.output.mkdir(exist_ok=True, parents=True)
            time.sleep(0.18)
            path = args.output / (name + ".png")
            subprocess.run(["import", "-window", window, path], check=True)
            if name.startswith("row-"):
                pixels = subprocess.check_output(
                    ["magick", path, "-depth", "8", "rgb:-"]
                )
                width = int(
                    subprocess.check_output(
                        ["magick", "identify", "-format", "%w", path]
                    )
                )

                def sample(x):
                    offset = 3 * scale * (width * 261 + x)
                    return pixels[offset : offset + 3]

                assert sample(49) == sample(76) == sample(491) != sample(536), name

    def expect(message, start=0):
        wait_for(ui, lambda: message in log.read_text()[start:], log)

    def key(gesture, message):
        start = len(log.read_text())
        xdo("key", "--delay", 100, gesture)
        try:
            expect(message, start)
        except RuntimeError:
            shot("unexpected")
            raise

    def preview(value):
        # Wait for the focused editor to be presented before sending the next key sequence.
        move(697, 320)
        xdo("click", 1)
        xdo("key", "--delay", 80, "ctrl+a")
        xdo("type", "--delay", 45, str(value))
        time.sleep(0.2)
        key("ctrl+Return", f"→  {value} dp")

    @contextmanager
    def run(root=project, duplicate=False):
        nonlocal window, log, ui, target_log, target
        with tempfile.TemporaryDirectory(dir=project) as runtime:
            env = dict(
                os.environ,
                XDG_RUNTIME_DIR=runtime,
                XDG_SESSION_TYPE="x11",
                LIBSIMPLE_PLATFORM_BACKEND="x11",
                XMODIFIERS="@im=none",
            )
            for name in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
                env.pop(name, None)
            target_log = Path(runtime) / "target.log"
            log = Path(runtime) / "studio.log"
            with launch(
                [args.fixture, source] + (["--duplicate"] if duplicate else []),
                target_log,
                env,
            ) as target:
                wait_for(target, lambda: "ready" in target_log.read_text(), target_log)
                command = [
                    args.studio,
                    "--project",
                    root,
                    "-a",
                    "studio.source.fixture",
                    "-v",
                ]
                with launch(
                    command + (["--light"] if args.light else []), log, env
                ) as ui:
                    expect("已读取")
                    window = xdo(
                        "search", "--onlyvisible", "--name", "^Simple Studio$"
                    ).splitlines()[0]
                    xdo("windowraise", window, "windowfocus", window)
                    time.sleep(0.2)
                    if duplicate:
                        move(68, 268)
                        xdo("click", 1)
                        time.sleep(0.2)
                    move(165, 304 if duplicate else 268)
                    xdo("click", 1)
                    expect("parent=2 " if duplicate else "parent=1 ")
                    yield

    window = log = ui = target_log = target = None
    with run():
        shot("row-hover")
        if args.output:
            xdo("mousedown", 1)
            try:
                shot("row-pressed")
            finally:
                xdo("mouseup", 1)
            move(68, 268)
            shot("row-arrow")
        key("F4", "已核对 Width = 144")
        preview(216)
        assert source.read_bytes() == page(144)
        key("alt+z", "已撤销草稿")
        assert source.read_bytes() == page(144)
        key("F4", "已核对 Width = 144")
        preview(216)
        shot("confirm")
        key("ctrl+s", "已保存")
        assert source.read_bytes() == page(216)
        key("alt+z", "216  →  144 dp")
        assert source.read_bytes() == page(216)
        key("ctrl+s", "已保存")
        assert source.read_bytes() == page(144)
        key("F4", "已核对 Width = 144")
        preview(216)
        key("ctrl+s", "已保存")
        assert source.read_bytes() == page(216)

    with run():
        assert "width=216" in target_log.read_text()
        key("F4", "已核对 Width = 216")
        preview(120)
        previous = source.stat()
        source.write_bytes(page(217))
        os.utime(source, ns=(previous.st_atime_ns, previous.st_mtime_ns))
        key("ctrl+s", "外部修改")
        assert source.read_bytes() == page(217)
        key("F4", "源码与运行时版本不同")
        shot("conflict")
        source.write_bytes(page(216))
        key("F4", "已核对 Width = 216")
        preview(112)
        other = xdo(
            "search", "--onlyvisible", "--name", "^Source fixture$"
        ).splitlines()[0]
        xdo("windowfocus", other, "key", "F5")
        wait_for(
            target, lambda: target_log.read_text().count("width=216") == 2, target_log
        )
        xdo("windowfocus", window)
        key("ctrl+s", "只读")
        assert source.read_bytes() == page(216)

    outside = project / "subdirectory"
    outside.mkdir()
    with run(root=outside):
        key("F4", "不在指定项目内")
    with run(duplicate=True):
        key("F4", "多个实例")
    assert source.read_bytes() == page(216)
    source.write_bytes(page("model.value"))
    with run():
        expect("binding=Width at=3:")
        key("F4", "使用绑定")
    assert source.read_bytes() == page("model.value")

    part = project / "Part.gui"
    main = b'import "Part.gui"; component Main { Part Card {} }'
    body = b'component Part { Button Action { Width: 144; Text: "Apply"; } }'
    source.write_bytes(main)
    part.write_bytes(body)
    with run():
        key("F4", "定义  Part.gui:1:11")
        shot("import")
        move(68, 268)
        xdo("click", 1)
        time.sleep(0.2)
        move(168, 304)
        xdo("click", 1)
        expect("parent=2 ")
        key("F4", "定义  Part.gui:1:11")
        shot("import-child")
        for file, original in ((part, body), (source, main)):
            file.write_bytes(original + b" // changed")
            key("F4", "依赖已过期")
            xdo("key", "ctrl+s")
            assert file.read_bytes() == original + b" // changed"
            file.write_bytes(original)
            key("F4", "定义  Part.gui")
        assert source.read_bytes() == main and part.read_bytes() == body


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(parse_args(), Path(directory))
