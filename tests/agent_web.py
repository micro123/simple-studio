"""Exercise Agent processes and Web UI against a loopback Responses fixture."""

import json
import os
import shutil
import subprocess
import sys
import threading
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from playwright.sync_api import expect, sync_playwright

build, out = (Path(arg).resolve() for arg in sys.argv[1:])
installed = (build / "tools/studio_agent.py").is_file()
root = build if installed else Path(__file__).resolve().parents[1]
python = build / "python.exe" if installed and os.name == "nt" else sys.executable
out.mkdir(parents=True)
requests = []
slow = threading.Event()
release = threading.Event()
started = threading.Event()
finish = threading.Event()
tools_returned = threading.Event()
finish_property = threading.Event()


class Provider(BaseHTTPRequestHandler):
    def do_POST(self):
        assert (
            self.path == "/v1/responses"
            and self.headers.get("Authorization") == "Bearer local-fixture"
        )
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert body["store"] is False and body["model"] == "demo"
        assert {t["name"] for t in body["tools"]} >= {
            "studio_control",
            "studio_help",
            "docs_search",
            "gui_describe_control",
        }
        requests.append(body)
        last = body["input"][-1]
        if last.get("content") == "失败":
            self.send_error(401)
            return
        if last.get("content") == "停止":
            slow.set()
            release.wait(8)
            return
        if last.get("content") == "后台问题":
            started.set()
            assert finish.wait(12)
        if last.get("content") in (
            "把标题改为中文",
            "让计数器每次加二",
            "跨页写入",
            "缺少理由",
            "越权调用",
        ):
            multiple = last["content"] == "让计数器每次加二"
            assert "propose_edits" in {t["name"] for t in body["tools"]}
            if last["content"] == "越权调用":
                output = [
                    {
                        "type": "function_call",
                        "name": "write_file",
                        "arguments": "{}",
                        "call_id": "blocked",
                    }
                ]
            else:
                output = [
                    {
                        "type": "function_call",
                        "name": "project_query",
                        "arguments": json.dumps(
                            {"view": "lines", "file": file, "query": "", "start": 1}
                        ),
                        "call_id": "read-" + file,
                    }
                    for file in (
                        ["Main.gui", "counter.lua"] if multiple else ["Main.gui"]
                    )
                ]
        elif last.get("call_id", "").startswith("read-"):
            question = next(
                m["content"] for m in reversed(body["input"]) if m.get("role") == "user"
            )
            edits = [
                {
                    "file": "Main.gui",
                    "reason": "让中文用户能直接读懂页面标题。",
                    "before": 'Text: "Counter"',
                    "after": 'Text: "计数器"',
                }
            ]
            if question == "让计数器每次加二":
                edits[0].update(
                    reason="按钮文案需与步长一致。",
                    before='Text: "Increment"',
                    after='Text: "加二"',
                )
                edits.append(
                    {
                        "file": "counter.lua",
                        "reason": "将每次点击的增量从一改为二。",
                        "before": "self.count + 1",
                        "after": "self.count + 2",
                    }
                )
            elif question == "跨页写入":
                edits[0]["file"] = "counter.lua"
            elif question == "缺少理由":
                edits[0]["reason"] = " "
            output = [
                {
                    "type": "function_call",
                    "name": "propose_edits",
                    "arguments": json.dumps({"edits": edits}),
                    "call_id": "suggest",
                }
            ]
        elif last.get("content") == "为什么没有生效？":
            selection = json.JSONDecoder().raw_decode(
                body["input"][0]["content"].split(" ", 1)[1]
            )[0]["工作台选区"]
            assert selection["property"]["name"] == "Flex"
            assert selection["property"]["designerValue"] == 1
            assert selection["parent"]["name"] == "Stack"
            assert selection["revision"] == 6 and selection["id"] == 2
            assert "project_query" in [tool["name"] for tool in body["tools"]]
            output = [
                {
                    "type": "function_call",
                    "name": "gui_describe_control",
                    "arguments": json.dumps({"control": "Panel", "member": "Flex"}),
                    "call_id": "flex",
                }
            ]
        elif last.get("call_id") == "flex":
            assert json.loads(json.loads(last["output"])["text"])["property"] == "Flex"
            tools_returned.set()
            assert finish_property.wait(15)
            output = [
                {
                    "type": "message",
                    "content": [
                        {"type": "output_text", "text": "已查询 Panel 的 Flex 属性。"}
                    ],
                }
            ]
        elif last.get("content") == "诊断构建":
            names = {t["name"] for t in body["tools"]}
            assert {"studio_diagnose", "project_query"} <= names
            output = [
                {
                    "type": "function_call",
                    "name": "studio_diagnose",
                    "arguments": json.dumps({"topic": "build"}),
                    "call_id": "diag",
                }
            ]
        elif last.get("call_id") == "diag":
            assert not json.loads(json.loads(last["output"])["text"])["connected"]
            output = [
                {
                    "type": "message",
                    "content": [
                        {
                            "type": "output_text",
                            "text": "工作台不可用，无法确认构建状态。",
                        }
                    ],
                }
            ]
        elif last.get("content") == "事件来源":
            assert "studio_diagnose" not in [t["name"] for t in body["tools"]]
            assert "project_query" in [t["name"] for t in body["tools"]]
            assert "仅可查询磁盘" in body["input"][0]["content"]
            output = [
                {
                    "type": "function_call",
                    "name": "project_query",
                    "arguments": json.dumps(
                        {
                            "view": "nodes",
                            "file": "Main.gui",
                            "query": "Increment",
                            "start": 1,
                        }
                    ),
                    "call_id": "event",
                }
            ]
        elif last.get("call_id") == "event":
            event = json.loads(json.loads(last["output"])["text"])["rows"][0]
            text = (
                event["file"]
                + "#"
                + str(event["line"])
                + " "
                + event["value"]["events"][0]
            )
            output = [
                {"type": "message", "content": [{"type": "output_text", "text": text}]}
            ]
        elif last.get("content") == "长回答":
            output = [
                {
                    "type": "message",
                    "role": "assistant",
                    "content": [
                        {
                            "type": "output_text",
                            "text": "\n".join(
                                f"第{i}步  在设计器中查看属性与事件。"
                                for i in range(1, 51)
                            ),
                        }
                    ],
                }
            ]
        elif last.get("content") == "未开放工具":
            output = [
                {
                    "type": "function_call",
                    "name": "unknown_tool",
                    "arguments": "{}",
                    "call_id": "x",
                }
            ]
        elif last.get("role") == "user":
            output = [
                {
                    "type": "function_call",
                    "name": "gui_describe_control",
                    "arguments": '{"control":"Button","member":"Click"}',
                    "call_id": "member",
                },
                {
                    "type": "function_call",
                    "name": "studio_control",
                    "arguments": "{}",
                    "call_id": "a",
                },
                {
                    "type": "function_call",
                    "name": "studio_help",
                    "arguments": '{"topic":"designer"}',
                    "call_id": "b",
                },
            ]
        else:
            assert [v["call_id"] for v in body["input"][-2:]] == ["a", "b"]
            assert "F2" in last["output"]
            assert (
                json.loads(json.loads(body["input"][-3]["output"])["text"])["event"]
                == "Click"
            )
            output = [
                {
                    "type": "message",
                    "role": "assistant",
                    "content": [
                        {
                            "type": "output_text",
                            "text": "## 绑定按钮事件\n在 **控件树** 中选择 `Increment`，检查 `Click` 事件。\n\n```gui\nButton Increment {\n    on Click { script.increment() }\n}\n```\n\n|属性|含义|\n|---|---|\n|Height|控件高度|\n\n<script>void 0</script>",
                        }
                    ],
                }
            ]
        data = json.dumps({"output": output, "status": "completed"}).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


@contextmanager
def app(project, light=False, **settings):
    env = dict(
        os.environ,
        OPENAI_API_KEY="local-fixture",
        OPENAI_MODEL="demo",
        OPENAI_BASE_URL=f"http://127.0.0.1:{server.server_port}/v1",
        STUDIO_LIGHT="1" if light else "0",
        XDG_STATE_HOME=str(out / "state"),
        XDG_CONFIG_HOME=str(out / "config"),
        STUDIO_AGENT_CONFIG="",
        STUDIO_BUILD=str(build),
        PYTHONUTF8="1",
        STUDIO_ASSISTANT_CONTEXT=json.dumps(
            {
                "file": "Main.gui",
                "type": "Button",
                "name": "Increment",
                "events": ["Click"],
                "catalog": {"properties": {"Height": "float"}, "events": ["Click"]},
            }
        ),
    )
    env.update(settings)
    cmd = [
        python,
        "-B",
        "-X",
        "utf8",
        "-c",
        "from studio_agent import run;from pathlib import Path;import sys;run(Path(sys.argv[1]),serve=True)",
        project,
    ]
    with subprocess.Popen(
        cmd, cwd=root / "tools", env=env, stdout=subprocess.PIPE
    ) as process:
        url = process.stdout.readline().decode().strip()
        assert url.startswith("http://127.0.0.1:")
        page = browser.new_page(viewport={"width": 1060, "height": 780})
        errors = []
        page.on("pageerror", lambda exc: errors.append(str(exc)))
        try:
            page.goto(url)
            page.locator("#project + #pages button").first.wait_for()
            yield page
            assert not errors, errors
        finally:
            page.close()
            process.terminate()
            process.wait(6)


def shot(name):
    p.screenshot(path=out / (name + ".png"))


def send(text):
    p.locator("#question").fill(text)
    p.locator("#question").press("Enter")


def click(key):
    p.locator("#" + key).click()


def answered(n=1):
    expect(p.locator("article")).to_have_count(n, timeout=9000)
    expect(p.locator("#question")).to_have_value("")


def activate(context):
    port = int(p.url.split(":")[2].split("/")[0])
    marker = next(
        json.loads(path.read_bytes())
        for path in (out / "state").rglob("active.json")
        if json.loads(path.read_bytes())["port"] == port
    )
    response = p.request.post(
        p.url.split("/#")[0] + "/api",
        data=json.dumps({"op": "open", "context": context}),
        headers={"X-Studio": marker["launch"]},
    )
    assert response.ok


with ThreadingHTTPServer(("127.0.0.1", 0), Provider) as server, sync_playwright() as pw:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    browser = pw.chromium.launch(
        channel="msedge" if os.name == "nt" else "chrome",
        headless=True,
        env={k: v for k, v in os.environ.items() if k != "OPENAI_API_KEY"},
    )
    project = shutil.copytree(root / "examples/counter", out / "计数器")
    (project / "views").mkdir()
    (project / "views/Main.gui").write_text(
        "component Other { Panel OtherPanel { } }", encoding="utf8"
    )
    (project / "theme.gui").write_text(
        "component Theme { Panel ThemePanel { } }", encoding="utf8"
    )
    other = shutil.copytree(project, out / "另一个计数器")
    (project / "agent.json").write_text("{}", encoding="utf8")
    with app(project) as p:
        expect(p.locator("#question")).to_have_value(
            "Button Increment 怎么用？请给一个简短示例。"
        )
        shot("dark")
        click("preview")
        expect(p.locator("#content")).to_contain_text("Panel Root")
        shot("preview")
        click("ok")
        assert requests == []
        click("send")
        answered()
        click("logs")
        expect(p.locator("#logView")).to_be_visible()
        expect(p.locator("#logList")).to_contain_text("MCP 工具调用")
        shot("logs")
        click("logs")
        expect(p.locator("#feed")).to_be_visible()
        assert {"project_query", "workbench_snapshot", "propose_edits"} <= {
            t["name"] for t in requests[0]["tools"]
        }
        for control in ("include", "choose", "inspect", "propose"):
            expect(p.locator("#" + control)).to_be_hidden()
        assert "script.increment" not in requests[0]["input"][0]["content"]
        assert "OtherPanel" not in str(requests[0])
        assert json.loads(json.loads(requests[1]["input"][-2]["output"])["text"])[
            "events"
        ] == ["Click"]
        assert (
            p.locator("article h2").count()
            == p.locator("article table").count()
            == p.locator("article pre").count()
            == 1
        )
        assert p.locator("article script").count() == 0
        shot("markdown")
        p.context.grant_permissions(["clipboard-read", "clipboard-write"])
        p.locator("article button").first.click()
        expect(p.locator("article button").first).to_contain_text("已复制")
        click("rename")
        p.locator("#content input").fill("按钮事件")
        click("ok")
        expect(p.locator("#path")).to_contain_text("按钮事件")
        (project / "Main.gui").write_text(
            (project / "Main.gui")
            .read_text(encoding="utf8")
            .replace("Panel Root", "Panel Updated"),
            encoding="utf8",
        )
        send("如何调试？")
        answered(2)
        assert "Panel Updated" in requests[-2]["input"][0]["content"]
        assert "script.increment" not in requests[-2]["input"][0]["content"]
        assert requests[-2]["input"][-2]["role"] == "assistant"
        click("new")
        expect(p.locator("article")).to_have_count(0)
        p.locator("#question").fill("另一会话的草稿")
        p.locator("#chats button", has_text="按钮事件").click()
        answered(2)
        p.locator("#chats button", has_text="新会话").click()
        expect(p.locator("#question")).to_have_value("另一会话的草稿")
        activate({"file": "Main.gui", "prompt": "解释当前控件的布局。"})
        expect(p.locator("#question")).to_have_value(
            "另一会话的草稿\n解释当前控件的布局。"
        )
        activate({"file": "Main.gui", "prompt": "解释当前控件的布局。"})
        expect(p.locator("#question")).to_have_value(
            "另一会话的草稿\n解释当前控件的布局。"
        )
        activate({"file": "Main.gui"})
        expect(p.locator("#question")).to_have_value(
            "另一会话的草稿\n解释当前控件的布局。"
        )
        expect(p.locator("article")).to_have_count(0)
        send("未开放工具")
        expect(p.locator("#notice")).to_contain_text("协议")
        send("失败")
        expect(p.locator("#notice")).to_contain_text("401")
        expect(p.locator("#question")).to_have_value("失败")
        shot("failure")
        send("停止")
        expect(p.locator("#progress summary")).to_contain_text("等待模型回复")
        assert slow.wait(3)
        expect(p.locator("#question")).to_have_value("")
        expect(p.locator(".question").last).to_contain_text("停止")
        shot("sending")
        click("send")
        expect(p.locator("#notice")).to_contain_text("已停止")
        expect(p.locator("#question")).to_have_value("停止")
        release.set()
        click("delete")
        click("ok")
        answered(2)
        p.locator("#pages button", has_text="views/Main.gui").click()
        expect(p.locator("#path")).to_contain_text("views/Main.gui")
        send("第二个同名页面")
        answered()
        assert (
            "OtherPanel" in requests[-2]["input"][0]["content"]
            and len(requests[-2]["input"]) == 2
        )
        assert "Increment" not in str(requests[-2])
        click("project")
        expect(p.locator("#path")).to_contain_text("整个项目")
        send("分析页面之间的关系")
        answered()
        assert (
            len(requests[-2]["input"]) == 2
            and "views/Main.gui" in str(requests[-2])
            and "OtherPanel" not in str(requests[-2])
            and "script.increment" not in str(requests[-2])
        )
        assert "Studio Counter" not in str(requests[-2])
        p.locator("#pages button", has_text="theme.gui").click()
        expect(p.locator("#path")).to_contain_text("theme.gui")
        send("后台问题")
        assert started.wait(4)
        activate({"file": "theme.gui", "prompt": "再解释当前页面。"})
        expect(p.locator("#question")).to_be_disabled()
        expect(p.locator("#question")).to_have_value("")
        click("project")
        expect(p.locator("#path")).to_contain_text("整个项目")
        p.locator("#question").fill("工程草稿")
        p.locator("#pages button", has_text="theme.gui").click()
        expect(p.locator("#question")).to_be_disabled()
        expect(p.locator("#question")).to_have_value("")
        click("project")
        expect(p.locator("#question")).to_have_value("工程草稿")
        finish.set()
        p.locator("#pages button", has_text="theme.gui").click()
        expect(p.locator("#path")).to_contain_text("theme.gui")
        expect(p.locator("article")).to_have_count(1)
        expect(p.locator("#question")).to_have_value("再解释当前页面。")
        expect(p.locator(".question")).to_contain_text("后台问题")
        click("project")
        expect(p.locator("#path")).to_contain_text("整个项目")
        expect(p.locator("#question")).to_have_value("工程草稿")
        expect(p.locator("article")).to_have_count(1)
        shot("project")
        p.set_viewport_size({"width": 390, "height": 720})
        shot("small")
        p.set_viewport_size({"width": 390, "height": 420})
        p.locator("#question").fill("请说明当前页面的布局和控件关系。\n" * 12)
        assert p.locator("#question").bounding_box()["height"] < 80
        assert p.locator("#feed").bounding_box()["height"] > 80
        expect(p.locator("#send")).to_be_in_viewport()
        shot("short-composer")
        p.set_viewport_size({"width": 390, "height": 720})
        click("toggle")
        shot("drawer")
    with app(project, True) as p:
        expect(p.locator("#path")).to_contain_text("按钮事件")
        expect(p.locator("article")).to_have_count(2)
        shot("light")
        click("project")
        expect(p.locator("#path")).to_contain_text("整个项目")
        expect(p.locator(".question")).to_contain_text("分析页面之间的关系")
        send("长回答")
        answered(2)
        expect(p.locator("article").last).to_contain_text("第50步")
        assert p.locator("#send").bounding_box()["y"] < 740
        shot("long")
        (project / "theme.gui").unlink()
        click("refresh")
        p.locator("#pages button", has_text="theme.gui").click()
        expect(p.locator("#notice")).to_contain_text("文件已移除")
        expect(p.locator(".question")).to_contain_text("后台问题")
        expect(p.locator("#send")).to_be_disabled()
    with app(other) as p:
        assert p.locator("article").count() == 0
        send("独立项目")
        answered()
        assert len(requests[-2]["input"]) == 2
        send("事件来源")
        answered(2)
        expect(p.locator("article").last).to_contain_text(
            "Main.gui#6 on Click { script.increment() }"
        )
        shot("event")
        expect(p.locator("#diagnose")).to_be_hidden()
        click("project")
        click("diagnose")
        click("preview")
        expect(p.locator("#content")).to_contain_text("调试栈与变量")
        shot("consent")
        click("ok")
        send("诊断构建")
        answered()
        expect(p.locator("#diagnose")).not_to_be_checked()
        expect(p.locator("article")).to_contain_text("工作台不可用")
        shot("diagnostics")
    prop_project = shutil.copytree(root / "examples/counter", out / "属性测试")
    selected = {
        "file": "Main.gui",
        "component": "Main",
        "type": "Panel",
        "name": "Root",
        "revision": 6,
        "id": 2,
        "parent": {"type": "Panel", "name": "Stack"},
        "property": {
            "name": "Flex",
            "group": "布局",
            "designerValue": 1,
            "localCount": 1,
            "mixed": False,
            "locked": False,
        },
        "prompt": "当前属性 Flex 的值来自哪里？为什么可能没有生效？",
    }
    with app(prop_project, STUDIO_ASSISTANT_CONTEXT=json.dumps(selected)) as p:
        expect(p.locator("#preview")).to_contain_text("Flex = 1")
        click("preview")
        expect(p.locator("#content")).to_contain_text("Stack")
        shot("property-context")
        p.keyboard.press("Escape")
        expect(p.locator("#preview")).to_be_focused()
        send("为什么没有生效？")
        assert tools_returned.wait(6)
        expect(p.locator("#progress summary")).to_contain_text("第 2 轮")
        expect(p.locator("#progress ol")).to_contain_text("工具已返回")
        expect(p.locator("#progress ol")).to_contain_text("Panel.Flex")
        shot("progress")
        click("logs")
        expect(p.locator("#logList")).to_contain_text("gui_describe_control")
        assert "为什么没有生效" not in p.locator("#logList").inner_text()
        click("logs")
        click("project")
        expect(p.locator("#progress")).to_be_hidden()
        expect(p.locator("#preview")).not_to_contain_text("Flex")
        click("logs")
        expect(p.locator("#logList")).to_contain_text("暂无")
        expect(p.locator("#logList")).not_to_contain_text("gui_describe_control")
        click("logs")
        p.locator("#pages button", has_text="Main.gui").click()
        expect(p.locator("#progress summary")).to_contain_text("第 2 轮")
        finish_property.set()
        answered()
        expect(p.locator(".question small")).to_contain_text("Flex")
        p.locator(".activity summary").first.press("Enter")
        expect(p.locator("#messages ol")).to_be_visible()
        shot("completed")
    with app(prop_project, True, STUDIO_ASSISTANT_CONTEXT=json.dumps(selected)) as p:
        p.set_viewport_size({"width": 390, "height": 720})
        p.locator("#messages summary").click()
        expect(p.locator("#messages ol")).to_contain_text("成员说明")
        assert p.locator("main").evaluate("e=>e.scrollWidth <= e.clientWidth")
        shot("progress-light")
    edits = shutil.copytree(root / "examples/counter", out / "修改确认")
    gui, lua = edits / "Main.gui", edits / "counter.lua"
    initial, script = gui.read_bytes(), lua.read_bytes()
    with app(edits) as p:
        send("越权调用")
        expect(p.locator("#notice")).to_contain_text("协议")
        send("跨页写入")
        expect(p.locator("#notice")).to_contain_text("修改目标不在本轮授权")
        send("缺少理由")
        expect(p.locator("#notice")).to_contain_text("原因")
        send("把标题改为中文")
        answered()
        expect(p.locator("article")).to_contain_text("中文用户")
        shot("proposal")
        p.get_by_role("button", name="查看差异", exact=True).press("Enter")
        expect(p.locator("#content")).to_contain_text("中文用户")
        expect(p.locator(".added")).not_to_have_count(0)
        shot("review")
        p.keyboard.press("Escape")
        assert gui.read_bytes() == initial
        click("new")
        expect(p.locator(".review")).to_have_count(0)
        p.locator("#chats button", has_text="把标题改为中文").click()
        p.get_by_text("查看差异", exact=True).click()
        gui.write_bytes(initial + b"\n")
        click("ok")
        expect(p.locator("#notice")).to_contain_text("版本冲突")
        assert gui.read_bytes() == initial + b"\n"
        p.get_by_text("放弃建议", exact=True).click()
        expect(p.locator(".review")).to_have_count(0)
        gui.write_bytes(initial)
        assert lua.read_bytes() == script
    with app(edits, True) as p:
        click("project")
        expect(p.locator("#path")).to_contain_text("整个项目")
        send("让计数器每次加二")
        answered()
        p.get_by_text("查看差异", exact=True).click()
        expect(p.locator("#content")).to_contain_text("增量")
        expect(p.locator("#content")).to_contain_text("self.count + 2")
        assert gui.read_bytes() == initial and lua.read_bytes() == script
        shot("pair")
        p.set_viewport_size({"width": 390, "height": 720})
        expect(p.locator("#ok")).to_be_in_viewport()
        assert p.locator("#content").evaluate("e=>e.scrollWidth <= e.clientWidth")
        shot("review-small")
        p.locator("#content").press("End")
        expect(p.locator(".added").last).to_be_in_viewport()
        shot("review-end")
        click("ok")
        expect(p.locator(".review")).to_contain_text("已写入")
        assert gui.read_bytes() == initial.replace(b'"Increment"', '"加二"'.encode())
        assert lua.read_bytes() == script.replace(b"self.count + 1", b"self.count + 2")
        expect(p.get_by_role("button", name="查看撤销差异")).to_be_in_viewport()
        shot("written")
        p.get_by_text("查看撤销差异").click()
        expect(p.locator("#ok")).to_have_text("确认撤销")
        click("ok")
        expect(p.locator("article")).to_contain_text("已撤销")
        assert gui.read_bytes() == initial and lua.read_bytes() == script
        click("logs")
        expect(p.locator("#logList")).to_contain_text("用户确认撤销")
        assert "self.count" not in p.locator("#logList").inner_text()
    config = out / "config/simple-studio/agent.json"
    config.parent.mkdir(parents=True)
    upstream = json.loads((root / "examples/agent.example.json").read_bytes())
    upstream.update(
        base_url=f"http://127.0.0.1:{server.server_port}/v1/responses", model="demo"
    )
    config.write_text(json.dumps(upstream), encoding="utf-8-sig")
    configured = shutil.copytree(root / "examples/counter", out / "配置测试")
    with app(
        configured,
        OPENAI_BASE_URL="http://127.0.0.1:1",
        OPENAI_MODEL="wrong",
        OPENAI_API_KEY="wrong",
        STUDIO_AGENT_API_KEY="local-fixture",
    ) as p:
        expect(p.locator("#model")).to_have_text("demo")
        send("配置文件测试")
        answered()
        assert "local-fixture" not in p.content()
        assert "local-fixture" not in str(requests[-1])
    override = out / "指定配置.json"
    del upstream["api_key_env"]
    upstream["api_key"] = "local-fixture"
    override.write_text(json.dumps(upstream), encoding="utf8")
    with app(
        configured, STUDIO_AGENT_CONFIG=str(override), OPENAI_API_KEY="wrong"
    ) as p:
        send("独立配置测试")
        answered(2)
    count = len(requests)
    for content, hint in [
        ("{", "JSON"),
        (json.dumps(dict(upstream, api_key="test\ninvalid")), "无效字符"),
        ('{"base_url":"http://example.invalid/v1", "model":"demo"}', "HTTPS"),
        ('{"model":"demo"}', "base_url"),
        ('{"base_url":"https://example.invalid/v1","model":"demo"}', "密钥"),
    ]:
        config.write_text(content, encoding="utf8")
        with app(configured) as p:
            expect(p.locator("#notice")).to_contain_text(hint)
            expect(p.locator("#send")).to_be_disabled()
            assert len(requests) == count
    with app(configured, STUDIO_AGENT_CONFIG=str(out / "missing.json")) as p:
        expect(p.locator("#notice")).to_contain_text("STUDIO_AGENT_CONFIG")
        shot("config-error")
    browser.close()
    server.shutdown()
print("Agent sessions and Web UI passed", len(requests), "local requests")
