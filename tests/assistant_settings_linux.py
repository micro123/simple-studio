"""Check settings entry and configuration paths without contacting a provider."""

import argparse
import json
import os
from pathlib import Path
import signal
import subprocess

from edit_run_automation import capture, connect


def run(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    home = output / "home"
    home.mkdir(exist_ok=True)
    project = output / "project"
    project.mkdir(exist_ok=True)
    (project / "Main.gui").write_text(
        'component Main { TextBlock { Text: "Settings check"; } }', encoding="utf-8"
    )
    env = dict(os.environ)
    for key in ("STUDIO_AGENT_CONFIG", "XDG_CONFIG_HOME", "APPDATA"):
        env.pop(key, None)
    env.update(
        HOME=str(home),
        XDG_STATE_HOME=str(output / "state"),
        XDG_CACHE_HOME=str(output / "cache"),
        LIBSIMPLE_PLATFORM_BACKEND="x11",
        OPENAI_BASE_URL="http://127.0.0.1:9/v1",
        OPENAI_MODEL="fixture-before",
        OPENAI_API_KEY="fixture-only-key",
        STUDIO_CEF_DISABLE_SANDBOX="1",
    )
    config = home / ".config/simple-studio/agent.json"
    if args.case != "home":
        env["XDG_CONFIG_HOME"] = str(output / "xdg")
        config = output / "xdg/simple-studio/agent.json"
    if args.case in ("explicit", "invalid-path"):
        config = output / "custom/agent.json"
        env["STUDIO_AGENT_CONFIG"] = str(config)
    if args.case == "invalid-path":
        config.mkdir(parents=True, exist_ok=True)
    else:
        assert not config.exists(), "Use a fresh output directory"
    application = "studio-settings-linux-" + args.case
    client = None
    with (output / "studio.log").open("wb") as log:
        process = subprocess.Popen(
            [
                str(args.studio.resolve()),
                "--project", str(project), "--entry", "Main.gui",
                "--automation", application,
            ] + (["--light"] if args.light else []),
            env=env, stdout=log, stderr=log, start_new_session=True,
        )
        try:
            client = connect(application, args.devtools.resolve(), process)
            (window,) = client.windows()
            subprocess.run(
                ["xdotool", "search", "--pid", str(process.pid), "--name", "Simple Studio", "windowfocus", "--sync"],
                env=env, check=True, timeout=5,
            )
            window.find_one(automation_id="ViewMenu").click()
            window.locator(name="助手供应商设置…", visible=True).wait("visible").click()
            if args.case == "invalid-path":
                status = window.locator(automation_id="Status").wait(
                    lambda n: "无法读取助手配置" in n["value"]
                )
                assert "权限" not in status.describe()["value"]
                capture(window, output, "invalid-path")
                print("non-permission failure is reported accurately", flush=True)
                return
            try:
                window.locator(automation_id="AssistantProviderSettings").wait("visible")
            except TimeoutError:
                capture(window, output, "settings-blocked")
                print("status:", window.find_one(automation_id="Status").describe()["value"], flush=True)
                raise
            window.layout_stable()
            capture(window, output, "settings-open")
            assert window.find_one(automation_id="AssistantModel").describe()["value"] == "fixture-before"
            window.locator(name="取消", role="Button", visible=True).wait("visible").click()
            window.locator(automation_id="AssistantProviderSettings").wait("hidden")
            assert not config.exists()
            window.find_one(automation_id="ViewMenu").click()
            window.locator(name="助手供应商设置…", visible=True).wait("visible").click()
            window.locator(automation_id="AssistantProviderSettings").wait("visible")
            window.locator(name="保存并重启助手", role="Button", visible=True).wait("visible").click()
            window.locator(automation_id="AssistantProviderSettings").wait("hidden", timeout=12)
            saved = json.loads(config.read_text(encoding="utf-8"))
            assert saved["model"] == "fixture-before", saved
            assert saved["api_key_env"] == "OPENAI_API_KEY", saved
            assert "api_key" not in saved
            if args.case != "home":
                assert not (home / ".config/simple-studio/agent.json").exists()
            if args.case == "explicit":
                assert not (output / "xdg/simple-studio/agent.json").exists()
            print(args.case + ": open and save at expected path passed", flush=True)
        finally:
            if client:
                client.close()
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(5)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait(5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--case", choices=("home", "xdg", "explicit", "invalid-path"), default="home")
    parser.add_argument("--light", action="store_true")
    run(parser.parse_args())
