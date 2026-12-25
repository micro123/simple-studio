"""Reopen a trusted local project without starting its preview or candidate."""

import ctypes
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
studio = Path(sys.argv[1]).resolve()
host = studio.with_name("simple-studio-preview.exe")
profile = Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory(dir=studio.parent, prefix="工作区 ") as temp:
    root = Path(temp)
    os.environ["XDG_STATE_HOME"] = str(root / "state")
    shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/properties",
        root,
        dirs_exist_ok=True,
    )
    for light in [False, True]:
        file = root / f"{light}.workspace"
        args = [studio, "--verbose", "--workspace", file]
        setup = [
            "--project",
            root,
            "--entry",
            "Main.gui",
            "--preview-host",
            host,
            "--candidate",
            profile,
        ]
        if light:
            setup.append("--light")
        log = root / "session.log"
        with launch(log, args + setup) as (p, wait):
            wait("panels=PO-")
            v = View(p, "Simple Studio - Project")
            time.sleep(0.25)
            v.click(145, 72)
            time.sleep(0.15)
            v.click(192, 184)
            wait("panels=POI")
            v.press(key.VK_F9)
            wait("panels=PO-")
            v.click(27, 207)
            wait("panels=POI")
            time.sleep(0.25)
            v.click(823, 172)
            v.click(890, 172)
            time.sleep(0.3)
            v.click(132, 165)
            wait("file=Detail.gui")
            time.sleep(0.25)
            v.click(27, 147)
            wait("panels=P-I")
            v.close()
            assert p.wait(6) == 0
        data = json.loads(file.read_bytes())
        assert not data["group_properties"] and data["show_property_search"]
        assert data["documents"] == ["Main.gui", "Detail.gui"]
        assert data["active"] == "Detail.gui" and data["light"] == light
        assert Path(data["host"]) == host and Path(data["candidate"]) == profile
        assert data["layout"]["hidden"] == ["outline"]
        with launch(log, args) as (p, wait):
            wait("file=Detail.gui")
            wait("tabs=2")
            wait("run=构建并启动")
            wait("panels=P-I")
            wait("已恢复工作区")
            time.sleep(0.35)
            report = log.read_text(encoding="utf-8")
            assert (
                "preview_pid=" not in report
                and "正在构建" not in report
                and "PID " not in report
            )
            v = View(p, "Simple Studio - Project")
            v.close()
            assert p.wait(6) == 0
        restored = json.loads(file.read_bytes())
        assert restored["layout"] == data["layout"]
        assert not restored["group_properties"] and restored["show_property_search"]
print(
    "Reopened both themes with the same documents, active tab, layout and dormant tools"
)
