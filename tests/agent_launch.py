"""Exercise project-tool browser handoff and embedded owner lifetime."""

import json
import http.client
import queue
import threading
from urllib.parse import urlsplit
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
    if os.name != "nt":
        with subprocess.Popen(
            command, cwd=root, env=env, stdin=subprocess.PIPE
        ) as owner:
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
                assert (
                    (root / "opened").read_text() == "11"
                    if os.name != "nt"
                    else not (root / "opened").exists()
                )
                assert owner.poll() is None
                owner.stdin.close()
                assert owner.wait(5) == 0
                assert not list(root.rglob("active.json"))
            finally:
                if owner.poll() is None:
                    owner.kill()

    # Embedded mode hands one private URL to the host and never opens a browser.
    env.update(STUDIO_ASSISTANT_EMBEDDED="1")
    with subprocess.Popen(
        command,
        cwd=root,
        env=env,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
    ) as owner:
        try:
            ready = queue.Queue()
            threading.Thread(
                target=lambda: ready.put(owner.stdout.readline()), daemon=True
            ).start()
            endpoint = urlsplit(ready.get(timeout=8).strip())
            assert endpoint.hostname == "127.0.0.1" and endpoint.fragment
            assert (
                (root / "opened").read_text() == "11"
                if os.name != "nt"
                else not (root / "opened").exists()
            )
            context_env = dict(
                env, STUDIO_ASSISTANT_CONTEXT=json.dumps({"prompt": "Dock context"})
            )
            subprocess.run(
                command,
                cwd=root,
                env=context_env,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                check=True,
                timeout=6,
            )
            client = http.client.HTTPConnection(
                endpoint.hostname, endpoint.port, timeout=3
            )
            client.request("GET", "/", headers={"Host": endpoint.netloc})
            response = client.getresponse()
            assert response.status == 200 and b"textarea" in response.read()
            client.close()
            client = http.client.HTTPConnection(
                endpoint.hostname, endpoint.port, timeout=3
            )
            client.request(
                "POST",
                "/api",
                json.dumps({"op": "poll", "version": -1}),
                {"X-Studio": endpoint.fragment, "Origin": f"http://{endpoint.netloc}"},
            )
            response = client.getresponse()
            assert response.status == 200
            assert json.loads(response.read())["prompt"] == "Dock context"
            client.close()
            assert owner.poll() is None
            assert (
                (root / "opened").read_text() == "11"
                if os.name != "nt"
                else not (root / "opened").exists()
            )
            owner.stdin.close()
            assert owner.wait(5) == 0
            assert not list(root.rglob("active.json"))
        finally:
            if owner.poll() is None:
                owner.kill()
