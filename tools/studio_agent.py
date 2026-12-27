"""One local agent per Studio project. Session state is independent of the Web UI."""

import hashlib
import http.client
import json
import os
import re
import secrets
import site
import sqlite3
import subprocess
import sys
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from authoring import BUILD, INSTALLED, ROOT, STATE, Plan, atomic, gui_files, parse
from studio_assistant import endpoint

if not INSTALLED:
    site.addsitedir(str(BUILD / "modules"))

from markdown_it import MarkdownIt

WEB = ROOT / "ui/assistant"
MARKDOWN = (
    MarkdownIt("commonmark", {"html": False, "breaks": True})
    .enable("table")
    .disable(["image", "link", "autolink"])
)
WORKER = Path(__file__).with_name("studio_assistant.py")


def upstream():
    directory = Path(
        os.getenv("XDG_CONFIG_HOME") or os.getenv("APPDATA") or Path.home() / ".config"
    )
    custom = os.getenv("STUDIO_AGENT_CONFIG")
    path = Path(custom) if custom else directory / "simple-studio/agent.json"
    if not path.is_absolute():
        raise ValueError("请为 Agent 配置文件指定绝对路径")
    try:
        config = json.loads(path.read_bytes().decode("utf-8-sig"))
    except FileNotFoundError:
        if custom:
            raise ValueError("找不到 STUDIO_AGENT_CONFIG 指定的配置文件")
        return (
            os.getenv("OPENAI_BASE_URL") or "https://api.openai.com/v1",
            os.getenv("OPENAI_MODEL") or "gpt-4.1-mini",
            "OPENAI_API_KEY",
            "",
        )
    except (UnicodeError, json.JSONDecodeError):
        raise ValueError("请检查 Agent 配置文件的 UTF-8 编码和 JSON 格式")
    if (
        not isinstance(config, dict)
        or config.keys() - {"base_url", "model", "api_key_env", "api_key"}
        or not {"base_url", "model"} <= config.keys()
        or not all(isinstance(v, str) and v.strip() for v in config.values())
        or ("api_key_env" in config and "api_key" in config)
    ):
        raise ValueError("请核对 Agent 配置中的 base_url、model 和密钥字段")
    key_env = config.get("api_key_env", "")
    if key_env and not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", key_env):
        raise ValueError("api_key_env 应填写环境变量名")
    return (
        config["base_url"].strip(),
        config["model"].strip(),
        key_env.upper() if os.name == "nt" else key_env,
        config.get("api_key", ""),
    )


class Agent:
    def __init__(self, root, folder):
        self.root = root
        self.log_file = folder / "agent.jsonl"
        self.log_lock = threading.Lock()
        self.db = sqlite3.connect(folder / "history.sqlite", check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.db.executescript("""
            PRAGMA foreign_keys=ON;
            CREATE TABLE IF NOT EXISTS chats(
                id INTEGER PRIMARY KEY AUTOINCREMENT, scope TEXT NOT NULL,
                title TEXT NOT NULL DEFAULT '', touched INTEGER NOT NULL);
            CREATE TABLE IF NOT EXISTS turns(
                id INTEGER PRIMARY KEY, chat INTEGER REFERENCES chats(id) ON DELETE CASCADE,
                question TEXT NOT NULL, answer TEXT NOT NULL, label TEXT, tools TEXT);
            CREATE INDEX IF NOT EXISTS by_chat ON turns(chat,id);
        """)
        self.config_error = ""
        self.key_env = ""
        try:
            self.base, self.model, self.key_env, inline = upstream()
            self.api_key = (
                os.getenv(self.key_env, "").strip() if self.key_env else inline.strip()
            )
            self.provider = endpoint(self.base, self.api_key).hostname
        except OSError:
            self.config_error = "无法读取 Agent 配置文件，请检查访问权限"
        except ValueError as error:
            self.config_error = str(error)
        if self.config_error:
            self.model, self.provider = "配置错误", "请检查上游设置"
        self.lock = threading.Lock()
        self.version = 0
        self.active = 0
        self.jobs = {}
        self.errors = {}
        self.finished = {}
        self.selection = {}
        self.pages = []
        self.dark = os.getenv("STUDIO_LIGHT") != "1"
        self.log("agent_started", provider=self.provider, model=self.model)

    def log(self, event, **fields):
        record = {"time": time.time_ns(), "event": event, **fields}
        with self.log_lock:
            with self.log_file.open("a", encoding="utf8") as stream:
                stream.write(json.dumps(record, ensure_ascii=False) + "\n")

    def logs(self, limit=300):
        if not self.log_file.is_file():
            return []
        records = []
        for line in self.log_file.read_text(
            encoding="utf8", errors="replace"
        ).splitlines()[-limit:]:
            try:
                item = json.loads(line)
            except json.JSONDecodeError:
                continue
            if isinstance(item, dict) and isinstance(item.get("event"), str):
                records.append(item)
        return records

    def scope(self, chat):
        row = self.db.execute("SELECT scope FROM chats WHERE id=?", (chat,)).fetchone()
        if not row:
            raise ValueError("该会话已删除，请重新选择")
        return row[0]

    def select(self, scope, new=False):
        if (
            scope
            and scope not in self.pages
            and not self.db.execute(
                "SELECT 1 FROM chats WHERE scope=?", (scope,)
            ).fetchone()
        ):
            raise ValueError("请从当前工程选择 GUI 文件")
        row = self.db.execute(
            "SELECT id FROM chats WHERE scope=? ORDER BY touched DESC LIMIT 1", (scope,)
        ).fetchone()
        if new or not row:
            self.active = self.db.execute(
                "INSERT INTO chats(scope,touched) VALUES(?,?)", (scope, time.time_ns())
            ).lastrowid
        else:
            self.active = row[0]

    def activate(self, context):
        self.pages = [rel.as_posix() for rel in gui_files(self.root)]
        file = Path(context.get("file", "")).as_posix()
        scope = next((p for p in self.pages if Path(p) == Path(file)), "")
        self.select(scope)
        self.selection = {self.active: context}
        self.version += 1
        self.opened = self.version

    def outline(self, scope, chat):
        if not scope:
            project = {"GUI 文件": self.pages}
            plan = Plan(self.root)
            raw = plan.read("studio.json")
            if raw:
                try:
                    cfg = json.loads(raw)
                    for key in ("kind", "page", "configuration", "target"):
                        if isinstance(cfg, dict) and isinstance(cfg.get(key), str):
                            project[key] = cfg[key]
                except json.JSONDecodeError:
                    project["提示"] = "studio.json 格式错误"
            app = plan.read("app.json")
            if app:
                try:
                    manifest = json.loads(app)
                    windows = manifest.get("windows", [])
                    project["窗口"] = [
                        {
                            k: v
                            for k, v in win.items()
                            if k in ("id", "page", "component", "owner", "modal")
                            and isinstance(v, (str, bool))
                        }
                        for win in windows
                        if isinstance(win, dict)
                    ]
                    entry = manifest.get("script", {}).get("entry")
                    if isinstance(entry, str):
                        project["脚本入口"] = Path(entry).name
                except (ValueError, TypeError, AttributeError):
                    project["应用清单"] = "无法读取窗口或脚本入口"
            return project
        if scope not in self.pages:
            return {"文件": scope, "提示": "文件已不在工程中，仅可查看历史"}
        text = Plan(self.root).read(scope)
        if text is None:
            raise ValueError("关联文件已移除，请刷新工程")
        data = {"文件": scope}
        try:
            info = parse({scope: text})[scope]
            data["组件"] = [d[0] for d in info["definitions"]]
            data["导入"] = info["imports"]
            data["控件"] = [(r[0] + " " + r[3]).strip() for r in info["references"]]
        except ValueError:
            data["提示"] = "已保存的页面有语法错误，无法提取结构"
        sel = self.selection.get(chat)
        if sel and sel.get("type"):
            data["工作台选区"] = {
                k: sel[k] for k in ("type", "name", "properties", "events") if k in sel
            }
        return data

    def state(self):
        chats = [
            dict(row)
            for row in self.db.execute(
                "SELECT id,scope,title FROM chats ORDER BY touched DESC"
            )
        ]
        turns = []
        for row in self.db.execute(
            "SELECT * FROM turns WHERE chat=? ORDER BY id", (self.active,)
        ):
            turns.append(
                {
                    "question": row["question"],
                    "html": MARKDOWN.render(row["answer"]),
                    "label": row["label"],
                    "tools": json.loads(row["tools"]),
                }
            )
        scope = self.scope(self.active)
        sel = self.selection.get(self.active, {})
        control = (sel.get("type", "") + " " + sel.get("name", "")).strip()
        return {
            "version": self.version,
            "opened": self.opened,
            "active": self.active,
            "project": self.root.name,
            "pages": self.pages,
            "chats": chats,
            "turns": turns,
            "control": control,
            "prompt": sel.get("prompt", ""),
            "scope": scope,
            "jobs": {key: value[1] for key, value in self.jobs.items()},
            "finished": self.finished,
            "error": self.config_error or self.errors.get(self.active, ""),
            "configured": not self.config_error,
            "dark": self.dark,
            "model": self.model,
            "provider": self.provider,
        }

    def send(self, chat, question, files, inspect, diagnose):
        if self.config_error:
            raise ValueError(self.config_error)
        scope = self.scope(chat)
        if scope and scope not in self.pages:
            raise ValueError("关联文件已移除")
        if not question.strip() or chat in self.jobs:
            raise ValueError("请输入问题并等待上一轮完成")
        if not isinstance(files, list) or any(
            p not in self.pages or (scope and p != scope) for p in files
        ):
            raise ValueError("附件超出会话范围")
        context = self.outline(scope, chat)
        if files:
            sources = {}
            for path in files:
                content = Plan(self.root).read(path)
                if content is None:
                    raise ValueError("未找到已保存的 GUI 文件")
                sources[path] = content
            context["已保存源码"] = sources
        encoded = json.dumps(context, ensure_ascii=False)
        if len(encoded.encode()) > 256 * 1024:
            raise ValueError("上下文超过 256 KiB，请减少附带的页面")
        label = scope or "整个项目"
        if "工作台选区" in context:
            sel = context["工作台选区"]
            label += " · " + (sel["type"] + " " + sel["name"]).strip()
        if files:
            label += " · 源码 " + ", ".join(files)
        messages = []
        history = self.db.execute(
            "SELECT * FROM turns WHERE chat=? ORDER BY id DESC LIMIT 4", (chat,)
        ).fetchall()
        for row in reversed(history):
            messages.extend(
                [
                    {"role": "user", "content": row["label"] + "\n" + row["question"]},
                    {"role": "assistant", "content": row["answer"]},
                ]
            )
        messages.append({"role": "user", "content": question})
        payload = json.dumps(
            {
                "context": encoded,
                "model": self.model,
                "base": self.base,
                "messages": messages,
            }
        ).encode()
        env = dict(
            os.environ,
            STUDIO_BUILD=str(BUILD),
            STUDIO_ASSISTANT_CONTEXT=json.dumps(
                self.selection.get(chat, {}), ensure_ascii=False
            ),
        )
        env.pop(self.key_env, None)
        env["OPENAI_API_KEY"] = self.api_key
        env["STUDIO_AGENT_LOG"] = str(self.log_file)
        env["STUDIO_ASSISTANT_SCOPE"] = "null"
        if diagnose and scope:
            raise ValueError("诊断只允许在项目会话使用")
        if inspect or diagnose:
            label += (" · 源码查询" if inspect else "") + (
                " · 项目诊断" if diagnose else ""
            )
            env["STUDIO_ASSISTANT_SCOPE"] = json.dumps(
                {
                    "root": str(self.root),
                    "scope": scope,
                    "inspect": inspect,
                    "diagnose": diagnose,
                }
            )
        worker = subprocess.Popen(
            [sys.executable, "-I", "-B", WORKER],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            env=env,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        self.log(
            "request_started",
            chat=chat,
            scope=scope or "project",
            inspect=bool(inspect),
            diagnose=bool(diagnose),
            model=self.model,
        )
        self.db.execute("UPDATE chats SET touched=? WHERE id=?", (time.time_ns(), chat))
        self.jobs[chat] = (worker, question)
        self.errors.pop(chat, None)

        def complete():
            output = worker.communicate(payload)[0]
            with self.lock:
                if chat not in self.jobs or self.jobs[chat][0] is not worker:
                    return
                del self.jobs[chat]
                self.version += 1
                result = (
                    json.loads(output)
                    if output
                    else {"error": "请求进程已退出，请重新发送"}
                )
                if "error" in result:
                    self.errors[chat] = result["error"]
                    self.log("request_failed", chat=chat, error=result["error"][:240])
                    return
                self.log("request_completed", chat=chat, tools=len(result["tools"]))
                self.finished[chat] = self.version
                with self.db:
                    self.db.execute(
                        "INSERT INTO turns(chat,question,answer,label,tools) VALUES(?,?,?,?,?)",
                        (
                            chat,
                            question,
                            result["answer"],
                            label,
                            json.dumps(result["tools"]),
                        ),
                    )
                    self.db.execute(
                        "UPDATE chats SET title=? WHERE id=? AND title=''",
                        (question.splitlines()[0][:36], chat),
                    )

        threading.Thread(target=complete, daemon=True).start()

    def command(self, req):
        op = req["op"]
        if op == "poll":
            if req.get("version") == self.version:
                return {"version": self.version}
            return self.state()
        if op == "logs":
            return {"logs": self.logs()}
        chat = req.get("chat", self.active)
        scope = self.scope(chat)
        if op == "preview":
            return self.outline(scope, chat)
        if op == "open":
            self.activate(req["context"])
            return {"ok": True}
        elif op == "refresh":
            self.pages = [rel.as_posix() for rel in gui_files(self.root)]
        elif op in ("scope", "new"):
            self.select(req["scope"], op == "new")
        elif op == "resume":
            self.active = chat
            self.db.execute(
                "UPDATE chats SET touched=? WHERE id=?", (time.time_ns(), chat)
            )
        elif op == "rename":
            title = req["title"].strip()
            if not title or len(title) > 64:
                raise ValueError("请输入 1 到 64 个字符的标题")
            self.db.execute("UPDATE chats SET title=? WHERE id=?", (title, chat))
        elif op == "delete":
            if chat in self.jobs:
                raise ValueError("请先停止当前会话的请求")
            self.db.execute("DELETE FROM chats WHERE id=?", (chat,))
            self.errors.pop(chat, None)
            self.finished.pop(chat, None)
            self.select(scope if scope in self.pages else "")
        elif op == "send":
            self.send(
                chat,
                req["question"].strip(),
                req["files"],
                req.get("inspect") is True,
                req.get("diagnose") is True,
            )
        elif op == "stop":
            if chat in self.jobs:
                self.jobs.pop(chat)[0].kill()
                self.errors[chat] = "已停止本地请求，问题已保留"
                self.log("request_stopped", chat=chat)
        else:
            raise ValueError("未知操作")
        self.version += 1
        return self.state()

    def close(self):
        with self.lock:
            for worker, _ in self.jobs.values():
                worker.kill()
            self.jobs.clear()
            self.db.close()


ASSETS = {
    "/": ("index.html", "text/html"),
    "/agent.css": ("agent.css", "text/css"),
    "/agent.js": ("agent.js", "text/javascript"),
}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, data, mime="application/json", status=200):
        body = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header(
            "Content-Security-Policy",
            "default-src 'self'; img-src 'none'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'; form-action 'none'",
        )
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path not in ASSETS:
            return self.send_error(404)
        name, mime = ASSETS[self.path]
        self.reply((WEB / name).read_bytes(), mime)

    def do_POST(self):
        server = self.server
        if (
            self.path != "/api"
            or self.headers.get("Host") != server.host
            or self.headers.get("Origin", server.origin) != server.origin
        ):
            return self.send_error(403)
        token = self.headers.get("X-Studio", "")
        if token not in (server.key, server.launch):
            return self.send_error(403)
        agent = server.agent
        try:
            req = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            if (req["op"] == "open") != (token == server.launch):
                return self.send_error(403)
            if req["op"] == "window":
                server.last_seen = time.monotonic()
                if server.identify:
                    server.identify(req["id"])
                return self.reply({"ok": True})
            with agent.lock, agent.db:
                data = agent.command(req)
            if req["op"] == "open":
                server.focus()
            else:
                server.last_seen = time.monotonic()
        except (ValueError, KeyError, TypeError, AttributeError) as error:
            return self.reply({"error": str(error)}, status=400)
        except (sqlite3.Error, OSError):
            return self.reply(
                {"error": "无法读写工程或会话，请检查目录和文件权限"}, status=500
            )
        self.reply(data)


def run(root, page="", *, serve=False):
    identity = hashlib.sha256(os.path.normcase(str(root)).encode()).hexdigest()
    folder = STATE / "agent" / identity
    folder.mkdir(parents=True, exist_ok=True)
    marker = folder / "active.json"
    context = json.loads(os.environ.pop("STUDIO_ASSISTANT_CONTEXT", "{}"))
    if page:
        context["file"] = page
    if marker.exists():
        previous = json.loads(marker.read_bytes())
        client = http.client.HTTPConnection("127.0.0.1", previous["port"], timeout=3)
        try:
            client.request(
                "POST",
                "/api",
                json.dumps({"op": "open", "context": context}),
                {"X-Studio": previous["launch"]},
            )
            if client.getresponse().status == 200:
                return
        except (OSError, http.client.HTTPException):
            pass
        finally:
            client.close()

    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        agent = server.agent = Agent(root, folder)
        with agent.db:
            agent.activate(context)
        server.host = f"127.0.0.1:{server.server_port}"
        server.origin = "http://" + server.host
        server.key = secrets.token_urlsafe()
        server.launch = secrets.token_urlsafe()
        url = server.origin + "/#" + server.key
        server.focus = lambda: None
        server.last_seen = time.monotonic()
        server.timeout = 0.5
        server.identify = None
        server.window = None
        try:
            atomic(
                marker,
                json.dumps(
                    {
                        "launch": server.launch,
                        "port": server.server_port,
                        "pid": os.getpid(),
                    }
                ),
            )
            edge = (
                Path(os.environ.get("ProgramFiles(x86)", ""))
                / "Microsoft/Edge/Application/msedge.exe"
            )
            if serve:
                print(url, flush=True)
            elif os.name == "nt" and edge.is_file():
                env = {
                    k: v
                    for k, v in os.environ.items()
                    if k not in ("OPENAI_API_KEY", agent.key_env)
                }
                subprocess.Popen(
                    [
                        edge,
                        "--app=" + url,
                        "--no-first-run",
                        "--disable-background-mode",
                        "--disable-sync",
                        "--window-size=1040,780",
                        "--user-data-dir=" + str(folder / "web"),
                    ],
                    env=env,
                )

                import win32gui

                # Edge may relaunch or transfer the app to an existing process.
                # Associate this page with its actual top-level HWND, not the launcher PID.
                def identify(page_id):
                    title = "Studio 助手 · " + page_id
                    for _ in range(25):
                        hwnd = win32gui.FindWindow("Chrome_WidgetWin_1", title)
                        if not hwnd:
                            matches = []

                            def read(candidate, _):
                                if (
                                    win32gui.IsWindowVisible(candidate)
                                    and page_id in win32gui.GetWindowText(candidate)
                                ):
                                    matches.append(candidate)

                            win32gui.EnumWindows(read, None)
                            hwnd = matches[0] if matches else 0
                        if hwnd:
                            server.window = hwnd
                            return
                        time.sleep(0.04)

                def focus():
                    hwnd = server.window
                    if hwnd and win32gui.IsWindow(hwnd):
                        if win32gui.IsIconic(hwnd):
                            win32gui.ShowWindow(hwnd, 9)
                        win32gui.BringWindowToTop(hwnd)

                server.identify = identify
                server.focus = focus
            else:
                webbrowser.open(url)
            while True:
                if server.window:
                    if not win32gui.IsWindow(server.window) or not win32gui.IsWindowVisible(
                        server.window
                    ):
                        break
                elif time.monotonic() - server.last_seen >= 180:
                    break
                server.handle_request()
        finally:
            marker.unlink(missing_ok=True)
            agent.close()
