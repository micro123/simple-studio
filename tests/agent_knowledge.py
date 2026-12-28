"""Query the same stdio MCP server used by Responses, including from relocated kits."""

import json
import os
import subprocess
import sys
from pathlib import Path


def check(build):
    installed = (build / "tools/studio_agent.py").is_file()
    root = build if installed else Path(__file__).resolve().parents[1]
    with subprocess.Popen(
        [
            build / ("simple-agent.exe" if os.name == "nt" else "simple-agent"),
            "--mcp",
        ],
        env=dict(
            os.environ,
            STUDIO_BUILD=str(build),
            SIMPLE_AGENT_PYTHON=str(
                build / "python.exe"
                if installed and os.name == "nt"
                else sys.executable
            ),
            SIMPLE_AGENT_ADAPTER=str(root / "tools/studio_mcp.py"),
        ),
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    ) as proc:

        def rpc(method, params):
            proc.stdin.write(
                json.dumps(
                    {"jsonrpc": "2.0", "id": 1, "method": method, "params": params}
                ).encode()
                + b"\n"
            )
            proc.stdin.flush()
            return json.loads(proc.stdout.readline())

        def ask(name, **args):
            reply = rpc("tools/call", {"name": name, "arguments": args})
            return json.loads(reply["result"]["content"][0]["text"])

        assert (
            "tools"
            in rpc(
                "initialize",
                {
                    "protocolVersion": "2025-11-25",
                    "capabilities": {},
                    "clientInfo": {"name": "fixture", "version": "1"},
                },
            )["result"]["capabilities"]
        )
        proc.stdin.write(b'{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
        proc.stdin.flush()
        assert all(
            t["annotations"]["readOnlyHint"]
            for t in rpc("tools/list", {})["result"]["tools"]
        )
        items = ask("gui_list_controls", query="")
        assert len(items["controls"]) > 100 and all(items["versions"])
        assert "Button" in ask("gui_list_controls", query="button")["controls"]
        assert (
            ask("gui_describe_control", control="Button", member="Click")["signature"][
                "arguments"
            ]
            == ""
        )
        assert (
            "string"
            in ask("gui_describe_control", control="TextBox", member="Changed")[
                "signature"
            ]["arguments"]
        )
        assert (
            ask("gui_describe_control", control="Button", member="Wrap")["type"]
            == "bool"
        )
        assert "error" in ask(
            "gui_describe_control", control="Button", member="Unknown"
        )
        for control in ("DataGrid", "ComboBox", "Button", "TextArea"):
            info = ask("gui_describe_control", control=control, member="")
            assert info["description"] and info["properties"]
            print(control, info["description"][:28])
        for q, kind in [
            ("绑定", "guide"),
            ("bind", "guide"),
            ("DataGrid", "example"),
            ("Button", "api"),
        ]:
            results = ask("docs_search", query=q, kind=kind)
            assert results and all(r["kind"] == kind for r in results)
            bodies = [ask("docs_read", id=r["id"])["body"] for r in results]
            assert any(q.lower() in text.lower() for text in bodies), q
            print(q, results[0]["location"])
        assert (
            rpc("tools/call", {"name": "docs_read", "arguments": {"id": "a"}})["error"][
                "code"
            ]
            == -32602
        )
        assert (
            rpc(
                "tools/call",
                {"name": "docs_search", "arguments": {"query": "a", "kind": "unknown"}},
            )["error"]["code"]
            == -32602
        )
        assert ask("docs_search", query="\"'{}", kind="all") == []
        print("OK", len(items["controls"]), "controls")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
