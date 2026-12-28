"""Exercise the Linux project tool, default browser handoff and owner lifetime."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

build = Path(sys.argv[1]).resolve()
kit = (
    build
    if (build / "tools/studio_agent.py").is_file()
    else Path(__file__).resolve().parents[1]
)
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    # Replace only the browser. Never print or persist the private URL.
    browser = root / "browser.py"
    browser.write_text("""import sys
from urllib.parse import urlsplit

assert urlsplit(sys.argv[1]).hostname == "127.0.0.1"
with open("opened", "a") as out:
    out.write("1")
""")
    command = [
        sys.executable,
        "-B",
        kit / "tools/studio_project.py",
        "assistant",
        root / "assistant-home",
    ]
    env = dict(
        os.environ,
        BROWSER=f'"{sys.executable}" "{browser}" %s',
        STUDIO_AGENT_CONFIG="",
        OPENAI_API_KEY="",
        STUDIO_BUILD=str(build),
        XDG_STATE_HOME=folder,
        XDG_CONFIG_HOME=folder,
        STUDIO_AGENT_OWNER_PIPE="1",
    )
    with subprocess.Popen(command, cwd=root, env=env, stdin=subprocess.PIPE) as owner:
        try:
            for _ in range(100):
                if (root / "opened").exists() or owner.poll() is not None:
                    break
                time.sleep(0.05)
            assert (root / "opened").read_text() == "1"
            subprocess.run(
                command,
                cwd=root,
                env=env,
                stdin=subprocess.DEVNULL,
                check=True,
                timeout=6,
            )
            assert (root / "opened").read_text() == "11"
            assert owner.poll() is None
            owner.stdin.close()
            assert owner.wait(5) == 0
            assert not list(root.rglob("active.json"))
        finally:
            if owner.poll() is None:
                owner.kill()

    # Simulate missing optional GTK bindings without starting a desktop application.
    (root / "gi.py").write_text('raise ImportError("no optional GTK")\n')
    env.update(PYTHONPATH=folder, STUDIO_ASSISTANT_WINDOW="1")
    with subprocess.Popen(command, cwd=root, env=env, stdin=subprocess.PIPE) as owner:
        try:
            owner.stdin.write(
                b'{"backend":"wayland","parent":"probe","activation":""}\n'
            )
            owner.stdin.flush()
            for _ in range(100):
                if (root / "opened").read_text() == "111" or owner.poll() is not None:
                    break
                time.sleep(0.05)
            assert (root / "opened").read_text() == "111"
            owner.stdin.close()
            assert owner.wait(5) == 0
            assert not list(root.rglob("active.json"))
        finally:
            if owner.poll() is None:
                owner.kill()
