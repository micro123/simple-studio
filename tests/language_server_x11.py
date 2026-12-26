"""Exercise a configured local server through the Studio script editor on X11."""

import os
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile
import time

from layout_baseline import launch, wait_for
from script_x11 import xdo

CASES = {
    "cpp": (
        "STUDIO_CLANGD",
        "scale.hpp",
        "struct Clock { int amplitude; };\nstruct Scale { /*量*/ int amplitude; int amount; };\n",
        '#include "scale.hpp"\nint value(Scale s) { /*量*/ return s.',
        "; }\n",
    ),
    "py": (
        "STUDIO_PYRIGHT",
        "scale.py",
        "amplitude = 1\n",
        "import scale as s\nvalue = s.",
        "\n",
    ),
    "lua": (
        "STUDIO_LUA_LS",
        "scale.lua",
        "return { amplitude = 1 }\n",
        'local s = require("scale")\nlocal value = s.',
        "\n",
    ),
}


def exercise(editor, language, tmp):
    variable, name, definition, before, after = CASES[language]
    if not os.environ.get(variable):
        print(f"Skipped {language}: {variable} is unset")
        return 77
    root = tmp / "project"
    root.mkdir()
    env = dict(
        os.environ,
        STUDIO_ROOT=str(root),
        STUDIO_PYTHON=sys.executable,
        STUDIO_TOOLS=str(Path(__file__).resolve().parents[1] / "tools"),
        HOME=str(tmp),
        XDG_RUNTIME_DIR=str(tmp),
        XDG_CACHE_HOME=str(tmp / "cache"),
        XDG_CONFIG_HOME=str(tmp / "config"),
        XDG_STATE_HOME=str(tmp / "state"),
        XDG_SESSION_TYPE="x11",
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        XMODIFIERS="@im=none",
    )
    for key in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    page = root / ("main." + language)
    target = root / name
    page.write_text(before + after)
    target.write_text(definition)
    log = tmp / "editor.log"

    def window(file):
        title = "^Studio Script - " + re.escape(file.name) + "$"

        def find():
            return sp.run(
                ["xdotool", "search", "--onlyvisible", "--name", title],
                capture_output=True,
                text=True,
            ).stdout.strip()

        win = wait_for(process, find, log)
        xdo("windowraise", win, "windowfocus", win)
        time.sleep(0.45)
        return win

    def press(*keys):
        xdo("key", "--delay", 110, *keys)

    with launch([editor, page, str(len(before.encode()))], log, env) as process:
        main = window(page)
        press("a", "m", "p", "l", "ctrl+j")

        def saved():
            press("ctrl+s")
            return page.read_text() == before + "amplitude" + after

        wait_for(process, saved, log)
        press("Left", "F12")
        window(target)
        press("underscore", "ctrl+s")
        offset = definition.rindex("amplitude")
        wait_for(
            process,
            lambda: target.read_text()
            == definition[:offset] + "_" + definition[offset:],
            log,
        )
        press("ctrl+shift+q")
        xdo("windowfocus", main)
        press("ctrl+shift+q")
        assert process.wait(timeout=5) == 0, log.read_text()
    return 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="studio-lsp-") as directory:
        sys.exit(exercise(sys.argv[1], sys.argv[2], Path(directory)))
