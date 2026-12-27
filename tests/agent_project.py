"""Local Responses round trips against disposable projects. No project code runs."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

build = Path(sys.argv[1]).resolve()
source = Path(__file__).resolve().parents[1]
installed = (build / "simple-app-host.exe").is_file()
kit = build if installed else source
python = build / "python.exe" if installed else sys.executable


class Provider(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        assert self.path == "/v1/responses"
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert all(t["strict"] for t in body["tools"])
        last = body["input"][-1]
        if last.get("role") == "user":
            output = [
                dict(
                    type="function_call",
                    name=name,
                    arguments=json.dumps(args),
                    call_id=str(i),
                )
                for i, (name, args) in enumerate(self.server.calls)
            ]
        else:
            results = [
                v["output"]
                for v in body["input"]
                if v.get("type") == "function_call_output"
            ]
            self.server.results = results
            lines = []
            for text in results:
                if text.startswith("{"):
                    if "rows" not in json.loads(text):
                        lines.append(text[:600])
                    for row in json.loads(text).get("rows", [])[:3]:
                        lines.append(
                            f"{row['file']}#{row['line']} {row['kind']} {row['value']}"
                        )
                else:
                    lines.append(text)
            output = [
                dict(
                    type="message",
                    content=[
                        dict(type="output_text", text="\n".join(lines) or "无匹配")
                    ],
                )
            ]
        data = json.dumps(dict(status="completed", output=output)).encode()
        self.send_response(200)
        self.end_headers()
        self.wfile.write(data)


def project(view, query="", file="", start=1):
    return "project_query", dict(view=view, file=file, query=query, start=start)


def ask(root, question, calls, scope="", **grant):
    server.calls = calls
    server.results = []
    result = subprocess.run(
        [python, "-I", "-B", kit / "tools/studio_assistant.py"],
        input=json.dumps(
            dict(
                model="fixture",
                base=f"http://127.0.0.1:{server.server_port}/v1",
                context="{}",
                messages=[dict(role="user", content=question)],
            )
        ).encode(),
        env=dict(
            os.environ,
            OPENAI_API_KEY="fixture",
            STUDIO_BUILD=str(build),
            STUDIO_ASSISTANT_SCOPE=json.dumps(
                dict(root=str(root), scope=scope, **grant)
            ),
        ),
        stdout=subprocess.PIPE,
        timeout=30,
        check=True,
    )
    response = json.loads(result.stdout)
    assert response.get("answer"), response
    print(question, response["answer"][:145])
    assert len(server.results) == len(calls)
    return [json.loads(v) if v.startswith("{") else v for v in server.results]


if __name__ == "__main__":
    with (
        ThreadingHTTPServer(("127.0.0.1", 0), Provider) as server,
        tempfile.TemporaryDirectory(dir=build) as temp,
    ):
        threading.Thread(target=server.serve_forever, daemon=True).start()
        root = Path(temp).resolve()
        books = shutil.copytree(kit / "examples/books", root / "books")
        gui, code, component, window = ask(
            books,
            "切换账户调用哪个动作？提示组件在哪里？",
            [
                project("nodes", "SwitchAccount"),
                project("scripts", "switch_account"),
                project("components", "Notice"),
                project("search", "owner", "app.json"),
            ],
        )
        assert "script.switch_account()" in gui["rows"][0]["value"]["events"][0]
        assert code["rows"][0]["kind"] == "action" and window["rows"]
        assert "Notice.gui" in str(component) and "reference" in str(component), (
            component
        )
        page, other, escape, sibling = ask(
            books,
            "当前页的布局和读取范围有哪些？",
            [
                project("nodes", "RowSpec"),
                project("lines", file="books.py"),
                project("lines", file="../books/Main.gui"),
                project("search", "Notice", file="Notice.gui"),
            ],
            "Main.gui",
        )
        assert page["rows"] and all("未授权" in v for v in (other, escape, sibling))
        scope = root / "scope"
        scope.mkdir()
        for path in (
            "templates/Scope.gui",
            "templates/scope.lua",
            "examples/counter/increment.cpp",
        ):
            shutil.copy2(kit / path, scope)
        lua, native = ask(
            scope,
            "采样如何连接到原生服务？",
            [
                project("scripts", "counter.math", "scope.lua"),
                project("scripts", "sample", "increment.cpp"),
            ],
        )
        assert "connect" in str(lua) and "ScriptResultSchema" in str(native)
        studio = root / "studio"
        studio.mkdir()
        shutil.copy2(source / "ui/Workbench.gui", studio)
        style, resources = ask(
            studio,
            "工作台 Chrome 样式从哪读取主题？",
            [project("styles", "Chrome"), project("search", 'resource("dark")')],
        )
        assert (
            'resource("dark")' in style["rows"][0]["value"]["body"]
            and resources["rows"]
        )
        if len(sys.argv) > 2:
            player = root / "player"
            player.mkdir()
            for filename in ("Settings.gui", "SettingsParts.gui"):
                shutil.copy2(Path(sys.argv[2]) / filename, player)
            refs, colors = ask(
                player,
                "设置行定义在哪一页？边框颜色来自哪里？",
                [project("components", "SettingsRow"), project("nodes", "border")],
            )
            assert any(
                row["value"].get("definitions") == ["SettingsParts.gui"]
                for row in refs["rows"]
                if row["kind"] == "reference"
            )
            assert "resource" in str(colors)
            shutil.copy2(sys.argv[3], scope)
            (layout,) = ask(
                scope,
                "分析工作台如何分列？",
                [project("nodes", "ColumnSpec", "AnalysisWorkbench.gui")],
            )
            assert "Grid" in str(layout) and "auto" in str(layout)
        server.shutdown()
