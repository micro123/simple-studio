"""Windows acceptance for provider settings and owned assistant restart.

Uses an isolated user configuration and state directory. No provider request is sent.
"""

import argparse
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import time

from edit_run_automation import capture, connect, write_text


def run(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    project = output / "project"
    project.mkdir(exist_ok=True)
    (project / "Main.gui").write_text(
        'component Main { TextBlock { Text: "Settings check"; } }', encoding="utf-8"
    )
    config = (
        output / "config/simple-studio/agent.json"
        if args.new_config
        else output / "agent.json"
    )
    initial = {"base_url": "http://127.0.0.1:9/v1", "model": "before"}
    if not args.new_config:
        config.write_text(json.dumps(initial), encoding="utf-8")
    env = dict(
        os.environ,
        STUDIO_AGENT_CONFIG=str(config),
        XDG_STATE_HOME=str(output / "state"),
        XDG_CONFIG_HOME=str(output / "config"),
        STUDIO_AGENT_TEST_KEY="fixture-only-key",
    )
    if args.new_config:
        env.pop("STUDIO_AGENT_CONFIG", None)
        env.update(
            OPENAI_MODEL="before",
            OPENAI_BASE_URL=initial["base_url"],
            OPENAI_API_KEY="fixture-only-key",
        )
    command = [
        str(args.studio.resolve()),
        "--project",
        str(project),
        "--entry",
        "Main.gui",
        "--automation",
        "settings-test",
    ]
    if args.light:
        command += ["--light"]
    log = (output / "studio.log").open("wb")
    process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    client = None
    try:
        client = connect("settings-test", args.devtools.resolve(), process)
        (window,) = client.windows()
        window.find_one(automation_id="CodeView").invoke()
        window.layout_stable()
        source = window.find_one(automation_id="source:Main.gui")
        source.focus()
        source.key(72, 6)
        root = output / "state/simple-studio/agent"

        def active(sample=None):
            for marker in root.glob("*/active.json"):
                try:
                    return marker, json.loads(marker.read_text())
                except (OSError, ValueError):
                    pass

        marker, first = window.until(active, timeout=20)
        folder = marker.parent
        window.locator(automation_id="StudioAssistantWeb").wait("visible", timeout=20)
        db = sqlite3.connect(folder / "history.sqlite")
        chats = db.execute("SELECT id,scope,title FROM chats ORDER BY id").fetchall()
        assert chats
        db.execute(
            "INSERT INTO turns(id,chat,question,answer,label,tools) VALUES(1,?,?,?,'fixture','[]')",
            (chats[0][0], "Fixture question", "Saved fixture answer"),
        )
        db.commit()

        def field(name, text):
            editor = window.find_one(automation_id=name)
            editor.scroll_into_view()
            window.layout_stable()
            write_text(window, editor, text)
            window.layout_stable()
            capture(window, output, name)

        def open_settings():
            window.find_one(automation_id="AssistantSettings").click()
            window.locator(automation_id="AssistantProviderSettings").wait("visible")
            window.layout_stable()

        def apply():
            window.locator(name="保存并重启助手", role="Button", visible=True).wait(
                "visible"
            ).click()

        def cancel():
            window.locator(name="取消", role="Button", visible=True).wait(
                "visible"
            ).click()
            window.locator(automation_id="AssistantProviderSettings").wait("hidden")

        def mode(key):
            box = window.find_one(automation_id="AssistantAuthentication")
            box.scroll_into_view()
            window.layout_stable()
            box.click()
            window.locator(value=key, role="Button", visible=True).wait(
                "visible"
            ).click()
            window.layout_stable()

        open_settings()
        capture(window, output, "settings-initial")
        field("AssistantModel", "after")
        capture(window, output, "settings-edited")
        assert (
            window.find_one(automation_id="AssistantModel").describe()["value"]
            == "after"
        )
        apply()
        capture(window, output, "settings-applied")
        window.locator(automation_id="AssistantProviderSettings").wait(
            "hidden", timeout=10
        )
        _, second = window.until(
            lambda s: (v if (v := active()) and v[1]["pid"] != first["pid"] else None),
            timeout=20,
        )
        window.locator(automation_id="StudioAssistantWeb").wait("visible", timeout=20)
        assert json.loads(config.read_text())["model"] == "after"
        events = [
            json.loads(line)
            for line in (folder / "agent.jsonl")
            .read_text(encoding="utf-8")
            .splitlines()
        ]
        assert [event for event in events if event["event"] == "agent_started"][-1][
            "model"
        ] == "after"
        assert (
            db.execute("SELECT id,scope,title FROM chats ORDER BY id").fetchall()
            == chats
        )
        print("save, new process, loaded model and history: passed", flush=True)

        open_settings()
        field("AssistantBaseUrl", "http://provider.invalid/v1")
        capture(window, output, "invalid-edited")
        apply()
        window.until(
            lambda s: any(n["visible"] and "HTTPS" in n["value"] for n in s["nodes"]),
            timeout=10,
        )
        assert json.loads(config.read_text())["base_url"] == initial["base_url"]
        assert active()[1]["pid"] == second["pid"]
        capture(window, output, "invalid-address")
        cancel()
        open_settings()
        assert (
            window.find_one(automation_id="AssistantBaseUrl").describe()["value"]
            == initial["base_url"]
        )
        capture(window, output, "cancel-before")
        field("AssistantModel", "cancelled")
        capture(window, output, "cancel-after")
        cancel()
        assert json.loads(config.read_text())["model"] == "after"
        print(
            "invalid address and cancel leave configuration/process unchanged: passed",
            flush=True,
        )

        window.find_one(automation_id="RestartAssistant").click()
        _, third = window.until(
            lambda s: (v if (v := active()) and v[1]["pid"] != second["pid"] else None),
            timeout=20,
        )
        window.locator(automation_id="StudioAssistantWeb").wait("visible", timeout=20)
        assert (
            db.execute("SELECT id,scope,title FROM chats ORDER BY id").fetchall()
            == chats
        )
        print("explicit restart and history: passed", flush=True)
        assert db.execute("SELECT answer FROM turns WHERE id=1").fetchone() == (
            "Saved fixture answer",
        )

        def saved_restart(previous):
            apply()
            window.locator(automation_id="AssistantProviderSettings").wait(
                "hidden", timeout=10
            )
            _, current = window.until(
                lambda s: (
                    v if (v := active()) and v[1]["pid"] != previous["pid"] else None
                ),
                timeout=20,
            )
            window.locator(automation_id="StudioAssistantWeb").wait(
                "visible", timeout=20
            )
            return current

        open_settings()
        mode("环境变量")
        field("AssistantBaseUrl", "https://provider.invalid/v1")
        field("AssistantKeyEnvironment", "STUDIO_AGENT_TEST_KEY")
        third = saved_restart(third)
        assert json.loads(config.read_text())["api_key_env"] == "STUDIO_AGENT_TEST_KEY"
        open_settings()
        mode("保存密钥到用户配置")
        field("AssistantApiKey", "fixture-only-key")
        assert "fixture-only-key" not in json.dumps(window.snapshot())
        capture(window, output, "masked-key")
        third = saved_restart(third)
        open_settings()
        assert (
            window.find_one(automation_id="AssistantApiKey").describe()["value"] == ""
        )
        field("AssistantModel", "stored-keep")
        third = saved_restart(third)
        assert json.loads(config.read_text())["api_key"] == "fixture-only-key"
        open_settings()
        field("AssistantBaseUrl", "https://another.invalid/v1")
        apply()
        window.until(
            lambda s: any(
                n["visible"] and "请输入当前服务" in n["value"] for n in s["nodes"]
            )
        )
        cancel()
        assert (
            json.loads(config.read_text())["base_url"] == "https://provider.invalid/v1"
        )
        print(
            "environment, masked stored key, blank preservation and server-change rejection: passed",
            flush=True,
        )
        config.write_text("{broken", encoding="utf-8")
        open_settings()
        field("AssistantBaseUrl", initial["base_url"])
        field("AssistantModel", "recovered")
        mode("无密钥（仅限本机 HTTP）")
        third = saved_restart(third)
        assert json.loads(config.read_text())["model"] == "recovered"
        assert not list(config.parent.glob(".agent-check-*.json"))
        assert db.execute("SELECT answer FROM turns WHERE id=1").fetchone() == (
            "Saved fixture answer",
        )
        db.close()
        print(
            "malformed configuration recovery and candidate cleanup: passed", flush=True
        )
        open_settings()
        capture(window, output, "settings-final")
        if args.hold:
            print("READY FOR VISUAL REVIEW", flush=True)
            end = time.monotonic() + args.hold
            while time.monotonic() < end and not (output / "continue").exists():
                time.sleep(0.2)
        print("assistant settings acceptance: passed", flush=True)
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
        log.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--light", action="store_true")
    parser.add_argument(
        "--new-config",
        action="store_true",
        help="Create default user configuration from environment defaults",
    )
    parser.add_argument("--hold", type=int, default=0)
    run(parser.parse_args())
