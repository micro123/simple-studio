"""Trusted Studio front end. Project files remain inert until explicit launch."""

import json
import os
import re
import ast
import shlex
import subprocess as sp
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, os.environ["STUDIO_TOOLS"])
import studio_project as projects
import release_panel as release
from diagnostics import Diagnostics
from live_session import LiveSession
from authoring import (
    BUILD,
    Plan,
    atomic,
    STATE,
    dump,
    local,
    pages_of,
    parse,
    references,
)

from simple import Model, action


def guarded(method):
    def invoke(self, *args):
        if self.plan and method.__name__ in (
            "dispatch_pack",
            "dispatch_deploy",
            "dispatch_test",
            "dispatch_profile",
        ):
            self.status = "有未应用变更    " + ", ".join(self.plan.after)
            return
        if method.__name__ not in ("dispatch_apply", "dispatch_undo", "dispatch_theme"):
            self.plan = None
            self.ready = False
        try:
            method(self, *args)
        except Exception as error:
            self.report = str(error)
            self.status = "操作未完成，请核对输入或文件版本"
            self.ready = False

    if method.__code__.co_argcount == 1:
        return action(lambda self: invoke(self))

    @action
    def with_text(self, text: str):
        invoke(self, text)

    return with_text


class Center(Model):
    root = ""
    query = ""
    title = ""
    report = ""
    status = ""
    kind = "1    语言    Python"
    style = "2    模板    空白"
    ready = False
    binding = False
    exception = False
    paused = False
    located = False
    undoable = False
    busy = False
    idle = True
    livePanel = False
    liveRunning = False
    liveConfirm = False
    liveFailed = False
    liveJump = False
    liveFiles = ""
    liveSaved = ""
    liveActive = ""
    liveState = ""
    liveDuration = ""
    liveIssue = ""
    liveIdentity = ""
    dark = os.environ.get("STUDIO_LIGHT") != "1"

    def __init__(self, host, args):
        super().__init__(host, args)
        self.task = self.last = None
        self.live = None
        self.polling = False
        self.light = not self.dark
        self.engine = "python"
        self.layout = "blank"
        self.plan = self.reverse = self.process = self.log = None
        self.page = os.environ.get("STUDIO_PAGE", "")

    replacing = False
    pattern = ""
    replacement = ""
    member = ""
    sample = ""

    def on_start(self):
        self.project = Path(os.environ["STUDIO_ROOT"])
        if not self.page:
            self.page = "Main.gui"
            if (self.project / projects.CONFIG).exists():
                try:
                    self.page = projects.load(Plan(self.project))["page"]
                except (ValueError, KeyError, TypeError, OSError):
                    # Keep migration and configuration diagnostics accessible.
                    pass
        self.root = str(self.project)
        button = os.environ.get("STUDIO_BUTTON")
        self.replacing = button == "@replace"
        if self.replacing:
            button = ""
        self.query = "event " + button + " handle_" + button if button else "format"
        self.describe()

    def describe(self):
        self.binding = False
        self.exception = False
        self.title = f"{self.project.name}    /    {self.page}"
        self.report = "输入命令可预览变更，应用前会再次核对文件版本。\n\nreplace 旧文字 新文字\nselect page Settings.gui\nselect configuration Debug\nselect target design\nselect sdk installed\nselect host /path/to/simple-app-host\nselect preview_host /path/to/preview\n\n新建时在上方输入空目录路径，选择语言与模板。"
        self.status = "设计和预览不会运行项目脚本。请仅运行受信任的项目。"

    @guarded
    def dispatch_open(self, path):
        root = Path(path).expanduser().resolve()
        if not root.is_dir():
            raise ValueError("目录不存在")
        self.paused = self.located = False
        self.leave_live()
        self.project = root
        self.page = "Main.gui"
        self.plan = self.reverse = None
        self.ready = False
        self.undoable = False
        self.describe()
        if (root / projects.CONFIG).exists():
            self.page = projects.load(Plan(root))["page"]
            self.describe()
        projects.remember(root)

    @guarded
    def dispatch_recent(self):
        path = STATE / "recent.json"
        self.report = (
            "\n".join(json.loads(path.read_text())) if path.exists() else "暂无记录"
        )

    @guarded
    def dispatch_kind(self, kind):
        self.engine = kind
        self.kind = "1    语言    " + kind

    @guarded
    def dispatch_layout(self, layout):
        self.layout = layout
        self.style = (
            "2    模板    "
            + dict(blank="空白", settings="设置", dashboard="仪表盘", ledger="账本")[
                layout
            ]
        )

    def preview(self, plan):
        self.plan = plan
        self.ready = bool(plan.after)
        self.title = f"变更预览    /    {plan.root.name}"
        diff = "".join(plan.diff())
        if len(diff.encode()) > 200000:
            self.ready = False
            raise ValueError("差异过大，请在命令行核对")
        self.report = diff or "没有变更"
        self.status = f"共 {len(plan.after)} 个文件待写入"

    @guarded
    def dispatch_new(self, path):
        self.preview(
            projects.change(
                Plan(Path(path).expanduser()), "new", [self.engine, self.layout]
            )
        )

    @action
    def switch_tools(self):
        self.replacing = not self.replacing

    @guarded
    def dispatch_source(self, kind):
        plan = Plan(self.project)
        if kind in ("replace", "replace-regex"):
            return self.preview(
                projects.change(plan, kind, [self.pattern, self.replacement], self.page)
            )
        if not self.pattern:
            raise ValueError("请输入搜索内容")
        pattern = re.compile(self.pattern)
        hits = []
        for file in sorted(self.project.rglob("*")):
            rel = file.relative_to(self.project)
            if (
                file.suffix not in (".py", ".lua", ".hpp", ".cpp", ".h", ".gui")
                or any(d.startswith((".", "build")) for d in rel.parts[:-1])
                or not file.is_file()
            ):
                continue
            text = plan.read(str(rel))
            if file.suffix == ".py":
                try:
                    ast.parse(text)
                except SyntaxError as error:
                    hits.append(f"{rel}:{error.lineno}    {error.msg}")
            for i, line in enumerate(text.splitlines(), 1):
                match = pattern.search(line)
                if not match:
                    continue
                if kind == "jump" and file.suffix != ".gui":
                    self.edit(
                        str(rel),
                        sum(map(len, text.splitlines(True)[: i - 1])) + match.start(),
                    )
                    self.status = f"{rel}    第 {i} 行"
                    return
                if kind != "jump":
                    hits.append(f"{rel}:{i}    {line.strip()[:220]}")
                if len(hits) >= 256:
                    break
            if len(hits) >= 256:
                break
        self.report = "\n".join(hits) or "没有匹配的源文件"
        self.status = f"搜索与诊断    {len(hits)} 项    最多显示 256 项"

    @guarded
    def dispatch_model(self, kind):
        name = self.member
        value = self.sample
        if kind == "list":
            cfg = json.loads(
                Plan(self.project).read(
                    Path(self.page).with_suffix(".preview.json").as_posix()
                )
                or "{}"
            )
            self.report = dump(
                {key: cfg.get(key, {}) for key in ("bindings", "resources")}
            )
            self.status = "设计模型    只编辑预览描述，脚本实现需同步"
            return
        self.preview(
            projects.change(Plan(self.project), "model", [kind, name, value], self.page)
        )

    @guarded
    def dispatch_inspect(self, text):
        if text.startswith("release "):
            _, key, value = text.split(" ", 2)
            if key not in ("version", "output", "runtime", "python", "plan", "observe"):
                raise ValueError("未知发布字段 " + key)
            plan, profile, _ = release.settings(self.project)
            if key == "version":
                release.name(value)
            profile[key] = value.split(";") if key == "runtime" else value
            plan.put(release.PROFILE, dump(profile))
            return self.preview(plan)
        op, *args = shlex.split(text)
        p = Plan(self.project)
        if op in ("search", "references"):
            pages = pages_of(p)
            if op == "references":
                hits = [
                    f"{path}    第 {pages[path].encode()[:a].count(bytes([10])) + 1} 行"
                    for path, a, _ in references(parse(pages), args[0])
                ]
            else:
                hits = [
                    f"{path}:{line}   {s.strip()}"
                    for path, value in pages.items()
                    for line, s in enumerate(value.splitlines(), 1)
                    if args[0] in s
                ]
            self.report = "\n".join(hits) or "无匹配"
            self.status = f"匹配 {len(hits)} 处"
        else:
            self.preview(projects.change(p, op, args, self.page))

    @guarded
    def dispatch_apply(self):
        if not self.plan:
            return
        self.reverse = self.plan.apply()
        if self.plan.root != self.project:
            self.leave_live()
        self.project = self.plan.root
        if projects.CONFIG in self.plan.after or "app.json" in self.plan.after:
            self.page = projects.load(Plan(self.project))["page"]
        self.title = f"{self.project.name}    /    {self.page}"
        self.ready = False
        self.undoable = True
        self.status = "已保存    回到已有工作台按 F5 重读"
        projects.remember(self.project)
        if self.plan.jump:
            self.edit(*self.plan.jump)
        self.plan = None

    @guarded
    def dispatch_undo(self):
        if self.reverse:
            self.reverse.apply()
            self.reverse = None
            self.page = (
                projects.load(Plan(self.project))["page"]
                if (self.project / projects.CONFIG).exists()
                else "Main.gui"
            )
            self.undoable = False
            self.describe()
            self.status = "已整体撤销"

    def edit(self, name, pos=0):
        file = local(self.project, name)
        offset = len(file.read_text(encoding="utf-8-sig")[:pos].encode())
        sp.Popen(
            [BUILD / "studio-script-editor", file, str(offset)],
            env=dict(os.environ, STUDIO_ROOT=str(self.project)),
        )

    @guarded
    def dispatch_editor(self):
        self.edit(json.loads(Plan(self.project).read("app.json"))["script"]["entry"])

    @guarded
    def dispatch_check(self):
        plan = Plan(self.project)
        cfg = projects.load(plan)
        projects.check(plan, cfg)
        self.report = dump(cfg)
        self.status = "配置检查通过"

    @guarded
    def dispatch_design(self):
        sp.Popen(
            [
                os.environ["STUDIO_PYTHON"],
                "-B",
                projects.__file__,
                "design",
                self.project,
            ]
        )

    def jump(self, key):
        if self.project != self.trace.root:
            raise ValueError("项目已切换，请重新运行")
        self.edit(*self.trace.positions[key])

    @guarded
    def dispatch_binding(self):
        self.jump("binding")

    @guarded
    def dispatch_exception(self):
        self.jump("exception")

    @guarded
    def dispatch_live(self):
        if self.live and self.live.desktop:
            self.liveConfirm = True
            self.status = "重新启动会结束当前会话，Lua 记录仅在本次会话内有效"
            return
        self.start_live()

    @guarded
    def dispatch_restart(self, choice):
        if not self.liveConfirm or not self.live:
            return
        if choice == "cancel":
            self.live.restart = ""
            self.liveConfirm = False
            self.status = "已取消重启，当前窗口继续运行"
            return
        if self.live.revoked:
            if choice == "save":
                raise ValueError("联调已撤销，请在原窗口保存，或选择放弃后重启")
            self.start_live()
            return
        self.live.draft = None
        self.live.restart = choice
        (self.live.root / ".studio-draft").touch()
        self.status = "正在等待当前操作和输入完成"

    def start_live(self):
        plan = Plan(self.project)
        cfg = projects.load(plan)
        app = json.loads(plan.read("app.json"))
        if (
            cfg["kind"] not in ("python", "lua")
            or (
                (len(app["windows"]) != 1 or app["script"].get("desktop"))
                and not app["script"].get("live")
            )
            or app["script"].get("services")
        ):
            raise ValueError("需使用纯脚本项目，多窗口项目需声明 script.live")
        host = projects.check(plan, cfg)
        manifest = projects.assets(plan)
        if not app["script"].get("desktop"):
            app["windows"][0]["page"] = cfg["page"]
        live = LiveSession(self.project, app, manifest)
        try:
            self.start_process(
                [
                    host,
                    live.root,
                    *projects.HOST_OPTIONS,
                    "--watch-pages",
                    "--watch-script",
                    "--diagnostics",
                    "--live-session",
                    live.session,
                    *(
                        ["--observe", os.environ["STUDIO_OBSERVE"]]
                        if os.environ.get("STUDIO_OBSERVE")
                        else []
                    ),
                ]
            )
        except Exception:
            live.folder.cleanup()
            raise
        self.live = live
        self.trace.live = self.live_event
        self.livePanel = self.liveRunning = True
        self.liveIdentity = f"{self.project.name}    /    {cfg['kind'].title()}    /    PID {self.process.pid}"
        self.refresh_live()
        self.status = "联调仅同步已保存的文件    停止后清理临时副本"

    def live_event(self, row):
        if (
            self.live
            and row.get("session") == self.live.session
            and row.get("state") == "draft"
        ):
            self.live.draft = row
        elif self.live and self.live.receive(row):
            self.refresh_live()

    def refresh_live(self):
        live = self.live
        with self.update():
            self.liveSaved = f"v{live.saved}"
            self.liveActive = f"v{live.active}" if live.active else "—"
            self.liveState = live.state
            self.liveDuration = live.duration
            self.liveIssue = live.issue
            self.liveFailed = bool(live.issue)
            self.live_position = live.position
            self.liveJump = live.position is not None
            self.liveFiles = "、".join(
                live.sources.get(name, name) for name in live.files
            )

    @guarded
    def dispatch_live_source(self):
        if not self.liveJump or self.trace.root != self.project:
            return
        file, line, col = self.live_position
        lines = (
            local(self.project, file)
            .read_bytes()
            .decode("utf-8-sig")
            .splitlines(keepends=True)
        )
        offset = 0
        if 0 < line <= len(lines):
            prefix = lines[line - 1].encode()[: max(0, col - 1)].decode(errors="ignore")
            offset = len("".join(lines[: line - 1])) + len(prefix)
        self.edit(file, offset)

    @guarded
    def dispatch_stop_live(self):
        if self.live:
            self.stop_process()
            self.liveConfirm = False
            self.liveState = "已停止"
            self.liveRunning = False
            self.status = "联调已停止    临时副本已清理"
        else:
            self.livePanel = False

    def leave_live(self):
        if self.live:
            self.stop_process()
        self.liveConfirm = self.liveRunning = self.livePanel = False

    @guarded
    def dispatch_run(self):
        self.start_process(
            [
                os.environ["STUDIO_PYTHON"],
                "-B",
                projects.__file__,
                "run",
                self.project,
                "--diagnostics",
                "--observe",
                os.environ.get("STUDIO_OBSERVE", ""),
            ]
        )

    @guarded
    def dispatch_debug(self, text):
        parts = text.split(maxsplit=2)
        if not parts or not parts[0].isidentifier():
            raise ValueError("输入 Python 动作名、可选断点行和 JSON 参数数组")
        line = int(parts[1]) if len(parts) > 1 else 0
        args = json.loads(parts[2]) if len(parts) > 2 else []
        if not isinstance(args, list) or line < 0:
            raise ValueError('例如 edit 44 ["2"]')
        entry = json.loads(Plan(self.project).read("app.json"))["script"]["entry"]
        if not entry.endswith(".py"):
            raise ValueError("动作调试需要 Python 模型")
        self.start_process(
            [
                os.environ["STUDIO_PYTHON"],
                "-B",
                Path(projects.__file__).with_name("debug_action.py"),
                self.project,
                parts[0],
                str(line),
                json.dumps(args),
            ],
            entry,
        )
        self.status = "正在调试 Python 动作    " + parts[0]

    @guarded
    def dispatch_resume(self, command):
        if self.paused:
            self.process.stdin.write((command + "\n").encode())
            self.process.stdin.flush()
            self.paused = self.trace.paused = False
            self.status = "动作执行中"

    @guarded
    def dispatch_location(self):
        self.jump("debug")

    def stop_process(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            self.process.wait(timeout=6)
        self.process = None
        if self.log:
            self.reader.close()
            self.log.close()
            Path(self.log.name).unlink()
            self.log = None
        if self.live:
            self.trace.live = None
            self.live.folder.cleanup()
            self.live = None

    def start_process(self, cmd, entry=""):
        self.stop_process()
        self.liveConfirm = self.liveRunning = self.livePanel = False
        self.trace = Diagnostics(self.project)
        self.offset = 0
        self.binding = False
        self.exception = False
        self.log = tempfile.NamedTemporaryFile(delete=False)
        self.reader = open(self.log.name, "rb")
        self.paused = self.located = False
        self.trace.debug_entry = entry
        try:
            self.process = sp.Popen(
                cmd,
                stdin=sp.PIPE if entry else None,
                stdout=self.log,
                stderr=sp.STDOUT,
                cwd=self.project if entry else None,
            )
        except OSError:
            self.stop_process()
            raise
        self.schedule_poll()
        self.status = "已启动运行目标    再次点击可重启"

    def schedule_poll(self):
        if not self.polling:
            self.after(180 if self.live else 250, self.poll)
            self.polling = True

    def poll(self):
        self.polling = False
        if not self.process:
            return
        code = self.process.poll()
        if self.live and code is None and self.live.sync():
            self.refresh_live()
        # Read the trailing diagnostics even when compilation wrote a large log.
        size = os.fstat(self.log.fileno()).st_size
        if size - self.offset > 262144:
            self.offset = size - 262144
            self.trace.partial = b""
            self.trace.lines.appendleft("输出过长，已跳过较早的日志")
        self.reader.seek(self.offset)
        data = self.reader.read(262144)
        self.offset += len(data)
        if data or code is not None:
            self.trace.feed(data, code is not None)
            if self.project == self.trace.root:
                self.report = self.trace.render(code)
                if self.trace.debug_entry:
                    self.located = "debug" in self.trace.positions
                    self.paused = self.trace.paused and code is None
                    if self.paused:
                        self.status = "已暂停    单步进入下一行，继续运行到下次断点"
                for key in ("binding", "exception"):
                    setattr(self, key, key in self.trace.positions)
        if code is None:
            if self.live and self.live.restart and self.live.draft:
                path = None
                try:
                    if self.live.restart == "save":
                        path = STATE / "drafts" / (self.live.session + ".json")
                        atomic(
                            path,
                            dump(
                                dict(
                                    project=str(self.project), **self.live.draft["data"]
                                )
                            ),
                        )
                    self.live.restart = ""
                    self.start_live()
                    if path:
                        self.status = "草稿已另存    " + str(path)
                    return
                except (OSError, ValueError, KeyError) as exc:
                    if self.live:
                        self.live.restart = ""
                    self.status = "无法重启    " + str(exc)
            self.schedule_poll()
            return
        if self.live:
            self.liveRunning = self.liveConfirm = False
            self.liveState = "启动失败" if code and not self.live.active else "已退出"
            if code and not self.liveFailed:
                self.liveFailed = True
                self.liveIssue = self.report[:2000]
        self.stop_process()
        self.status = f"运行目标退出    {code}"

    @guarded
    def dispatch_theme(self):
        self.light = not self.light
        self.dark = not self.light

    @guarded
    def dispatch_profile(self):
        report, issues = release.describe(self.project)
        self.title = "Windows 发布    /    " + self.project.name
        self.report = report
        self.status = (
            "请修复列出的文件问题"
            if issues
            else "配置只读预览    仅对可信项目执行打包或回归"
        )

    def start_release(self, action):
        if self.task:
            raise ValueError("发布进行中")
        self.task = release.Release(self.project, action)
        self.last = self.task.folder
        self.busy = True
        self.idle = False
        self.status = "正在执行    " + action + "    " + str(self.last)
        self.after(150, self.release_tick)

    @guarded
    def dispatch_pack(self):
        self.start_release("pack")

    @guarded
    def dispatch_deploy(self):
        self.start_release("deploy")

    @guarded
    def dispatch_test(self):
        self.start_release("test")

    @guarded
    def dispatch_cancel(self):
        if self.task:
            self.task.cancel()
            self.status = "正在等待子进程退出"

    @guarded
    def dispatch_output(self):
        os.startfile(release.settings(self.project)[2])

    @guarded
    def dispatch_logs(self):
        if not self.last:
            raise ValueError("本次会话还没有发布日志")
        self.report = (
            (self.last / "release.log").read_bytes()[-10000:].decode(errors="replace")
        )
        self.status = str(self.last)

    def release_tick(self):
        if not self.task.done():
            self.after(150, self.release_tick)
            return
        task, self.task = self.task, None
        self.busy = False
        self.idle = True
        try:
            status, report = task.result()
            self.status = status + "    " + str(task.folder)
            self.title = task.root.name + "    /    " + task.action
            self.report = report
        except (OSError, ValueError, KeyError) as error:
            self.status = "读取发布报告失败"
            self.report = str(error)

    def on_stop(self, *args):
        if self.task:
            self.task.cancel()
            self.task.child.wait(timeout=6)
        self.stop_process()
