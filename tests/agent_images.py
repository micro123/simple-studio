"""Real local image requests, GUI creation/correction and optional native canvas feedback."""

import argparse
import base64
from contextlib import ExitStack
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from PIL import Image, ImageDraw
from playwright.sync_api import expect, sync_playwright

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("build", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--native", action="store_true")
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
root = Path(__file__).resolve().parents[1]
output.mkdir(parents=True, exist_ok=True)
project = output / ("project-" + str(os.getpid()))
project.mkdir(exist_ok=True)
(project / "Main.gui").write_text(
    'component Main { Panel Root { Flex: 1; Padding: 24; Background: "#25303A"; TextBlock Title { Text: "Canvas feedback"; FontSize: 24; } Button Confirm { Text: "Confirm"; Width: 160; Height: 44; } } }'
)
gui = (
    'import "parts/OrderRow.gui"; import "parts/OrderDetail.gui"; component Generated { Panel Root { Padding: 24; OrderRow {} OrderDetail {} Button Confirm { Text: "确认"; Width: 120; Height: 36; } } }'
    + "\n//"
    + "设计标记" * 6000
)
calls = []
failures = []
stopping = threading.Event()
release_stop = threading.Event()
components = [
    (
        "parts/OrderStatus.gui",
        'component OrderStatus { TextBlock { Text: "待发货"; } }',
    ),
    (
        "parts/OrderRow.gui",
        'import "OrderStatus.gui"; component OrderRow { Row { TextBlock { Text: "订单行"; } OrderStatus {} } }',
    ),
    (
        "parts/OrderDetail.gui",
        'import "OrderStatus.gui"; component OrderDetail { Panel { TextBlock { Text: "订单详情"; } OrderStatus {} } }',
    ),
]


class Provider(BaseHTTPRequestHandler):
    compacted = False
    usage_sent = False

    def log_message(self, *unused):
        pass

    def do_POST(self):
        try:
            body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            assert body["store"] is False
            if body.get("tools"):
                assert "stage_edits" in {tool["name"] for tool in body["tools"]}
            calls.append(body)
            if len(calls) == 1:
                time.sleep(11)
            if not body.get("tools"):
                assert body["tool_choice"] == "none"
                type(self).compacted = True
                response = dict(
                    status="completed",
                    output=[
                        dict(
                            type="message",
                            content=[
                                dict(
                                    type="output_text",
                                    text="用户已确认参考设计，新建 Generated.gui；写入前需重新查询文件。",
                                )
                            ],
                        )
                    ],
                )
                encoded = json.dumps(response).encode()
                self.send_response(200)
                self.end_headers()
                self.wfile.write(encoded)
                return
            user = next(m for m in reversed(body["input"]) if m.get("role") == "user")
            content = user["content"]
            text = content if isinstance(content, str) else content[0]["text"]
            correction = "纠正" in text
            if correction:
                assert isinstance(content, str), content
            else:
                assert content[0]["type"] == "input_text"
                assert content[1]["type"] == "input_image"
                assert content[1]["image_url"].startswith("data:image/jpeg;base64,")
            if "停止附图" in text:
                stopping.set()
                release_stop.wait(20)
                return
            if "失败附图" in text:
                self.send_error(401)
                return
            if "输出耗尽" in text:
                response = dict(
                    status="incomplete",
                    incomplete_details=dict(reason="max_output_tokens"),
                    usage=dict(
                        input_tokens=15109,
                        output_tokens=8192,
                        output_tokens_details=dict(reasoning_tokens=7000),
                    ),
                    output=[
                        dict(
                            type="function_call",
                            name="propose_edits",
                            call_id="partial",
                            arguments=json.dumps(
                                dict(
                                    edits=[
                                        dict(
                                            file="Partial.gui",
                                            before="",
                                            after="incomplete",
                                            reason="partial",
                                        )
                                    ]
                                )
                            ),
                        )
                    ],
                )
                encoded = json.dumps(response).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(encoded)
                return
            last = body["input"][-1]
            if last.get("role") == "user":
                response = dict(
                    type="function_call",
                    name="project_query",
                    call_id="read",
                    arguments=json.dumps(
                        dict(
                            view="lines" if correction else "files",
                            file="Generated.gui" if correction else "",
                            query="",
                            start=1,
                        )
                    ),
                )
            else:
                assert last["type"] == "function_call_output"
                data = json.loads(last["output"])
                assert data.get("isError") is False or data.get("staged") is True, data
                if args.native:
                    observed = next(
                        m
                        for m in body["input"]
                        if m.get("type") == "function_call_output"
                        and m.get("call_id") == "snapshot"
                    )
                    snapshot = json.loads(json.loads(observed["output"])["text"])
                    assert snapshot["connected"] is True, snapshot
                    assert snapshot["active"] == "Main.gui"
                edit = dict(
                    file="Generated.gui",
                    reason=(
                        "按照设计图生成页面" if not correction else "纠正控件类型与宽度"
                    ),
                    before=(
                        ""
                        if not correction
                        else 'Button Confirm { Text: "确认"; Width: 120;'
                    ),
                    after=(
                        gui
                        if not correction
                        else 'ToggleButton Confirm { Text: "确认"; Width: 180;'
                    ),
                )
                response = dict(
                    type="function_call",
                    name="propose_edits",
                    call_id="draft",
                    arguments=json.dumps(dict(edits=[edit]), ensure_ascii=False),
                )
                staged = sum(
                    item.get("name") == "stage_edits" for item in body["input"]
                )
                if not correction and staged < len(components):
                    name, text = components[staged]
                    response = dict(
                        type="function_call",
                        name="stage_edits",
                        call_id=f"stage-{staged}",
                        arguments=json.dumps(
                            dict(
                                edits=[
                                    dict(
                                        file=name,
                                        reason="独立订单状态组件",
                                        before="",
                                        after=text,
                                    )
                                ]
                            ),
                            ensure_ascii=False,
                        ),
                    )
            outputs = [response]
            if args.native and last.get("role") == "user":
                outputs.insert(
                    0,
                    dict(
                        type="function_call",
                        name="workbench_snapshot",
                        call_id="snapshot",
                        arguments="{}",
                    ),
                )
            tokens = 100000 if not type(self).usage_sent else 5000
            type(self).usage_sent = True
            encoded = json.dumps(
                dict(
                    status="completed",
                    output=outputs,
                    usage=dict(input_tokens=tokens, output_tokens=100),
                )
            ).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(encoded)))
            self.end_headers()
            self.wfile.write(encoded)
        except Exception as error:
            failures.append(repr(error))
            self.send_error(500)


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(6)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(5)


with ExitStack() as stack:
    server = stack.enter_context(ThreadingHTTPServer(("127.0.0.1", 0), Provider))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    stack.callback(server.shutdown)
    env = dict(
        os.environ,
        OPENAI_API_KEY="",
        OPENAI_MODEL="image-fixture",
        OPENAI_BASE_URL=f"http://127.0.0.1:{server.server_port}/v1",
        STUDIO_AGENT_CONFIG="",
        XDG_STATE_HOME=str(output / ("state-" + str(os.getpid()))),
        XDG_CONFIG_HOME=str(output / "config"),
        STUDIO_BUILD=str(build),
        STUDIO_ASSISTANT_CONTEXT="{}",
    )
    workbench = None
    if args.native:
        from edit_run_automation import capture, connect

        native_log = stack.enter_context((output / "native.log").open("wb"))
        native = subprocess.Popen(
            [
                str(build / "simple-studio"),
                "--project",
                str(project),
                "--entry",
                "Main.gui",
                "--automation",
                "studio-image-feedback",
                "--verbose",
            ],
            env=env,
            stdout=native_log,
            stderr=native_log,
        )
        stack.callback(stop, native)
        client = connect(
            "studio-image-feedback",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools",
            native,
        )
        stack.callback(client.close)
        (workbench,) = client.windows()
        workbench.layout_stable()
        workbench.find_one(automation_id="SplitView").invoke()
        workbench.layout_stable()
        source = workbench.find_one(automation_id="source:Main.gui")
        source.focus()
        source.key(296, 2)
        workbench.locator(automation_id="PreviewStatus").wait(
            lambda n: "预览已显示" in n["value"], timeout=18
        )
        preview_client = connect(
            "studio-image-feedback-preview",
            build
            / "_deps/libsimple/tools/simple-native-devtools/simple-native-devtools",
            native,
        )
        stack.callback(preview_client.close)
        (preview_window,) = preview_client.windows()
        preview_window.locator(automation_id="Root").wait(
            lambda n: abs(n["bounds"][3] - 600) < 1
        )
        capture(preview_window, output, "canvas-filled-background")

    log = stack.enter_context((output / "service.log").open("wb"))
    service = subprocess.Popen(
        [
            sys.executable,
            "-B",
            "-c",
            "from studio_agent import run;from pathlib import Path;import sys;run(Path(sys.argv[1]),serve=True)",
            str(project),
        ],
        cwd=root / "tools",
        env=env,
        stdout=subprocess.PIPE,
        stderr=log,
    )
    stack.callback(stop, service)
    url = service.stdout.readline().decode().strip()
    assert url.startswith("http://127.0.0.1:"), url
    pw = stack.enter_context(sync_playwright())
    browser = pw.chromium.launch(channel="chrome", headless=True)
    stack.callback(browser.close)
    page = browser.new_page(viewport=dict(width=1024, height=800))
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.goto(url)
    expect(page.locator("#welcome")).not_to_have_text("正在打开工程…")
    sketch = Image.new("RGB", (640, 420), "white")
    draw = ImageDraw.Draw(sketch)
    draw.rectangle((32, 30, 600, 382), outline="black", width=3)
    draw.rectangle((200, 220, 400, 280), outline="black", width=3)
    draw.text((230, 240), "Confirm", fill="black")
    data = io.BytesIO()
    sketch.save(data, format="PNG")
    image = dict(name="设计草图.png", mimeType="image/png", buffer=data.getvalue())
    svg = b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 640 420"><defs><linearGradient id="g"><stop stop-color="#3265b4"/><stop offset="1" stop-color="#183352"/></linearGradient></defs><rect x="30" y="30" width="580" height="360" rx="16" fill="url(#g)"/><rect x="220" y="260" width="200" height="60" fill="white"/><text x="260" y="300" fill="black">Confirm</text></svg>'
    for name, content, message in (
        (
            "external.svg",
            b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20"><image href="https://example.invalid/image.png"/></svg>',
            "外链",
        ),
        (
            "script.svg",
            b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20"><script>throw 1</script></svg>',
            "脚本",
        ),
        ("invalid.svg", b"<svg><broken></svg>", "格式"),
        (
            "external-style.svg",
            b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20"><style>rect{fill:url(https://example.invalid/paint.svg)}</style></svg>',
            "外链",
        ),
        (
            "embedded.svg",
            b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20"><foreignObject><div/></foreignObject></svg>',
            "嵌入",
        ),
        (
            "entity.svg",
            b'<!DOCTYPE svg [<!ENTITY e "x">]><svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 20"><text>&e;</text></svg>',
            "实体",
        ),
        (
            "unsized.svg",
            b'<svg xmlns="http://www.w3.org/2000/svg"><rect width="10" height="10"/></svg>',
            "宽高",
        ),
    ):
        page.locator("#imageFiles").set_input_files(
            dict(name=name, mimeType="image/svg+xml", buffer=content)
        )
        expect(page.locator("#notice")).to_contain_text(message)
        expect(page.locator(".imageAttachment")).to_have_count(0)
    page.locator("#imageFiles").set_input_files(
        dict(name="设计.svg", mimeType="image/svg+xml", buffer=svg)
    )
    expect(page.locator(".imageAttachment")).to_have_count(1)
    page.locator(".imagePreview").click()
    expect(page.locator(".fullImage")).to_be_visible()
    assert (
        page.locator(".fullImage")
        .get_attribute("src")
        .startswith("data:image/jpeg;base64,")
    )
    page.screenshot(path=output / "svg-preview.png")
    page.locator("#modal button[value=cancel]").first.click()
    expect(page.locator(".imageAttachment")).to_have_count(1)
    page.locator(".imagePreview").click()
    expect(page.locator(".fullImage")).to_be_visible()
    page.screenshot(path=output / "image-preview-dark.png")
    page.locator("#modal button[value=cancel]").first.click()
    page.locator("#question").fill("根据草图新建 Generated.gui")
    page.locator("#send").click()
    expect(page.locator("#question")).to_be_disabled()
    expect(page.locator(".imageAttachment")).to_have_count(0)
    expect(page.locator("#imagePrivacy")).to_be_hidden()
    expect(page.locator("#progress ol")).to_contain_text("本阶段已等待", timeout=20000)
    page.screenshot(path=output / "agent-waiting-heartbeat.png")
    page.locator("#logs").click()
    expect(page.locator("#logList")).to_contain_text("phase_elapsed_ms")
    expect(page.locator("#logList")).to_contain_text("request=")
    page.screenshot(path=output / "agent-live-logs.png")
    page.locator("#logs").click()
    page.get_by_role("button", name="查看差异", exact=True).wait_for(timeout=30000)
    assert not (project / "Generated.gui").exists()
    assert not (project / "parts/OrderStatus.gui").exists()
    activity = page.locator("#messages details.activity").first
    activity.evaluate("panel => panel.open = true")
    activity.scroll_into_view_if_needed()
    page.screenshot(path=output / "context-progress.png")
    page.get_by_role("button", name="查看差异", exact=True).click()
    expect(page.locator("#modal")).to_contain_text("Generated.gui")
    assert Provider.compacted
    expect(activity).to_contain_text("上下文已整理")
    expect(activity).to_contain_text("API 实际输入")
    expect(activity).to_contain_text("已暂存 3 项建议")
    activity.locator("li").filter(
        has_text="已暂存 3 项建议"
    ).scroll_into_view_if_needed()
    page.screenshot(path=output / "staged-components-progress.png")
    page.screenshot(path=output / "create-review.png")
    page.locator("#ok").click()
    expect(page.locator("#messages")).to_contain_text("已确认写入磁盘")
    assert (project / "Generated.gui").read_text() == gui
    for name, text in components:
        assert (project / name).read_text() == text
        expect(page.locator("#pages")).to_contain_text(name)
    expect(page.locator(".imageAttachment")).to_have_count(0)
    page.locator("#question").fill("纠正：这是 ToggleButton，宽度应为 180")
    page.locator("#send").click()
    page.get_by_role("button", name="查看差异", exact=True).wait_for(timeout=30000)
    page.get_by_role("button", name="查看差异", exact=True).click()
    page.locator("#ok").click()
    page.wait_for_function(
        "document.querySelectorAll('#messages article').length === 2 && !document.getElementById('send').title.includes('停止')"
    )
    deadline = time.monotonic() + 5
    while (
        "ToggleButton" not in (project / "Generated.gui").read_text()
        and time.monotonic() < deadline
    ):
        page.wait_for_timeout(50)
    assert "ToggleButton" in (project / "Generated.gui").read_text()
    expect(page.locator(".imageAttachment")).to_have_count(0)
    page.screenshot(path=output / "correction-dark.png")
    page.locator("#imageFiles").set_input_files(image)
    expect(page.locator(".imageAttachment")).to_have_count(1)
    page.locator("#question").fill("失败附图")
    page.locator("#send").click()
    expect(page.locator("#notice")).to_contain_text("HTTP 401", timeout=15000)
    expect(page.locator(".imageAttachment")).to_have_count(1)
    expect(page.locator("#question")).to_have_value("失败附图")
    page.locator("#question").fill("输出耗尽")
    page.locator("#send").click()
    expect(page.locator("#notice")).to_contain_text(
        "达到最大输出 8192 tokens", timeout=15000
    )
    expect(page.locator("#progress")).to_contain_text("失败回复 API 用量")
    expect(page.locator("#progress")).to_contain_text("其中思考 7,000")
    assert not (project / "Partial.gui").exists()
    page.screenshot(path=output / "output-limit-failure.png")
    page.locator("#question").fill("停止附图")
    page.locator("#send").click()
    assert stopping.wait(5)
    expect(page.locator("#question")).to_be_disabled()
    expect(page.locator(".imageAttachment")).to_have_count(0)
    page.locator("#new").click()
    expect(page.locator("#question")).to_be_enabled()
    page.locator("#imageFiles").set_input_files(image)
    expect(page.locator(".imageAttachment")).to_have_count(1)
    page.locator("#chats button").nth(1).click()
    expect(page.locator("#question")).to_be_disabled()
    expect(page.locator(".imageAttachment")).to_have_count(0)
    page.locator("#send").click()
    expect(page.locator("#notice")).to_contain_text("已停止")
    expect(page.locator("#question")).to_have_value("停止附图")
    expect(page.locator(".imageAttachment")).to_have_count(1)
    release_stop.set()
    page.screenshot(path=output / "stopped-image-restored.png")
    page.locator("#new").click()
    expect(page.locator(".imageAttachment")).to_have_count(0)
    # Clipboard images and drag/drop use the same bounded decode path.
    encoded = base64.b64encode(data.getvalue()).decode()
    page.evaluate(
        """encoded => {
      const bytes = Uint8Array.from(atob(encoded), c => c.charCodeAt(0));
      const clipboardData = new DataTransfer();
      clipboardData.items.add(new File([bytes], '粘贴草图.png', {type:'image/png'}));
      document.getElementById('question').dispatchEvent(new ClipboardEvent('paste', {clipboardData,bubbles:true}));
    }""",
        encoded,
    )
    expect(page.locator(".imageAttachment")).to_have_count(1)
    page.evaluate(
        """encoded => {
      const bytes = Uint8Array.from(atob(encoded), c => c.charCodeAt(0));
      const dataTransfer = new DataTransfer();
      dataTransfer.items.add(new File([bytes], '拖入草图.png', {type:'image/png'}));
      document.getElementById('composer').dispatchEvent(new DragEvent('drop', {dataTransfer,bubbles:true}));
    }""",
        encoded,
    )
    expect(page.locator(".imageAttachment")).to_have_count(2)
    page.get_by_role("button", name="移除图片").first.click()
    page.evaluate("document.documentElement.classList.add('dark')")
    page.set_viewport_size(dict(width=390, height=720))
    expect(page.locator("#send")).to_be_in_viewport()
    page.screenshot(path=output / "images-dark-narrow.png")
    page.evaluate("document.documentElement.classList.remove('dark')")
    page.screenshot(path=output / "images-light-narrow.png")
    page.get_by_role("button", name="移除图片").click()
    if workbench:
        page.set_viewport_size(dict(width=1024, height=800))
        page.locator("#capture").click()
        try:
            expect(page.locator(".imageAttachment")).to_have_count(1, timeout=15000)
        except AssertionError:
            page.screenshot(path=output / "capture-error.png")
            print("capture error:", page.locator("#notice").inner_text(), flush=True)
            raise
        assert "可见画布" in page.locator(".imageAttachment").inner_text()
        image_url = page.locator(".imageAttachment img").get_attribute("src")
        (output / "captured-canvas.png").write_bytes(
            base64.b64decode(image_url.split(",", 1)[1])
        )
        capture(workbench, output, "native-canvas")
        page.screenshot(path=output / "native-feedback.png")

        def native_capture(value):
            result = subprocess.run(
                [str(build / "studio-author")],
                input=json.dumps(
                    dict(pages={}, workbench=str(project), scope="", capture=value)
                ),
                text=True,
                capture_output=True,
                check=True,
            )
            return json.loads(result.stdout)

        pending = native_capture("begin")["capture"]
        replacement = native_capture("begin")["capture"]
        expired = native_capture(pending)
        assert "error" in expired, list(expired)
        for _ in range(60):
            latest = native_capture(replacement)
            if "image" in latest:
                break
            time.sleep(0.05)
        assert "image" in latest, list(latest)
        print(
            "PASS: superseded capture rejected, replacement capture completed",
            flush=True,
        )
    assert not errors, errors
    assert not failures, failures
    assert len(calls) == 12, len(calls)
    assert sum(not body.get("tools") for body in calls) == 1
    invalid = page.evaluate("""async () => {
      const headers = {'X-Studio':sessionStorage.getItem('agent'),'Content-Type':'application/json'};
      const response = await fetch('/api', {method:'POST',headers,body:JSON.stringify({op:'send',
        question:'invalid',files:[],images:[{name:'remote',data_url:'https://example.invalid/image.png'}]})});
      return {status:response.status,body:await response.json()};
    }""")
    assert invalid["status"] == 400 and "内联" in invalid["body"]["error"], invalid
    oversize = page.evaluate("""async () => {
      const response = await fetch('/api', {method:'POST',headers:{'X-Studio':sessionStorage.getItem('agent'),
        'Content-Type':'application/json'},body:' '.repeat(4*1024*1024+1)});
      return {status:response.status,body:await response.json()};
    }""")
    assert oversize["status"] == 413 and "4 MiB" in oversize["body"]["error"], oversize
    for saved in Path(env["XDG_STATE_HOME"]).rglob("*"):
        if saved.suffix in (".sqlite", ".jsonl"):
            assert b"data:image/" not in saved.read_bytes(), saved.name
    print(
        "PASS: PNG/SVG input, SVG external/script/parse/size rejection, preview/paste/drop, single-send attachments, failure/stop restoration, session isolation, real tool rounds, GUI creation/correction, narrow themes"
        + (", native canvas feedback" if workbench else "")
    )
