"""Publish trusted samples through the installed Windows project center."""

import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import time
import win32con
from project_navigation_win32 import View, capture

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
bin_dir, work = map(lambda x: Path(x).resolve(), sys.argv[1:3])
work.mkdir(parents=True, exist_ok=True)
os.environ["XDG_STATE_HOME"] = str(work / "state")
tests = Path(__file__).resolve().parent
python = bin_dir / "python.exe"
for kind in sys.argv[3:] or ["lua", "python", "native", "mixed", "books"]:
    root = work / kind
    if kind == "books":
        shutil.copytree(bin_dir / "examples/books", root)
    else:
        sp.run(
            [
                python,
                "-X",
                "utf8",
                "-B",
                bin_dir / "tools/studio_project.py",
                "new",
                root,
                kind,
                "blank" if kind in ("lua", "python") else "dashboard",
                "--apply",
            ],
            check=True,
            stdout=sp.DEVNULL,
        )
    if kind in ("lua", "python"):
        assert len(list(root.iterdir())) == 3
    profile = json.loads((bin_dir / "examples/windows-x64.json").read_bytes())
    profile["plan"] = str(tests / "release.json")
    if kind != "native":
        profile["observe"] = "count,stats,action,summary"
    (root / "windows-x64.json").write_text(json.dumps(profile))
    out = root / "build-release-windows"
    env = dict(
        os.environ,
        STUDIO_ROOT=str(root),
        STUDIO_TOOLS=str(bin_dir / "tools"),
        STUDIO_PAGE="",
        STUDIO_PYTHON=str(python),
        PYTHONHOME=str(bin_dir),
        PYTHONUTF8="1",
    )
    with sp.Popen(
        [
            bin_dir / "simple-app-host.exe",
            bin_dir / "ui/project",
            "--renderer",
            "software",
        ],
        env=env,
    ) as p:
        try:
            time.sleep(2.6)
            v = View(p, "Simple Studio - Projects")

            def take(label):
                time.sleep(0.4)
                capture(v).save(work / f"{kind}-{label}.png")

            def action(x, op):
                before = set(out.glob(op + "-*"))
                v.click(x, 251)
                for _ in range(900):
                    new = set(out.glob(op + "-*")) - before
                    if new:
                        folder = new.pop()
                        status = folder / "result/status.json"
                        if status.exists():
                            time.sleep(0.65)
                            report = json.loads(status.read_bytes())
                            take(op)
                            assert report["status"] == "pass", report
                            print(kind, op, report["sha256"], flush=True)
                            return report
                    elif _ > 50:
                        break
                    time.sleep(0.1)
                take("error")
                raise AssertionError(op)

            v.click(313, 251)
            take("profile")
            if kind == "lua":
                v.click(894, 251)
                take("light")
                v.press(win32con.VK_TAB)
                take("focus")
            pack = action(431, "pack")
            latest = out / "latest.txt"
            prior = latest.read_bytes()
            archive = out / prior.decode() / "application.zip"
            assert hashlib.sha256(archive.read_bytes()).hexdigest() == pack["sha256"]
            if kind == "lua":
                v.click(431, 251)
                time.sleep(0.2)
                v.click(664, 251)
                time.sleep(0.55)
                take("cancel")
                assert latest.read_bytes() == prior
                assert len(list(out.glob("pack-*/result/status.json"))) == 1
                assert len(list(out.glob("pack-*"))) == 2
                pack = action(431, "pack")
                assert latest.read_bytes() != prior and archive.is_file()
                assert action(501, "deploy")["sha256"] == pack["sha256"]
            report = action(584, "test")
            assert report["sha256"] == pack["sha256"] and len(report["runs"]) == 2
            v.click(813, 251)
            take("logs")
            v.close()
            assert p.wait(6) == 0
        finally:
            if p.poll() is None:
                p.kill()
