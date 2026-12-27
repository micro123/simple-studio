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
from live_session import LiveSession, NativeBuild, service_call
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
    control_name = ""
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
    liveActivity = ""
    hasDraft = False
    serviceResult = ""
    serviceExample = "counter.math balance [3200, -78]"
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
    nativeStatus = ""
    building = False
    canRecover = False
    showRules = False
    showService = False
    dark = os.environ.get("STUDIO_LIGHT") != "1"

    def __init__(self, host, args):
        super().__init__(host, args)
        self.task = self.last = None
        self.live = self.backup = self.next_live = None
        self.builds = []
        self.build_number = 0
        self.closing = False
        self.run_job = None
        self.polling = False
        self.light = not self.dark
        self.engine = "python"
        self.layout = "blank"
        self.plan = self.reverse = self.process = self.log = None
        self.page = os.environ.get("STUDIO_PAGE", "")

    managing = False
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
        if button and button.startswith("@"):
            self.query = button[1:]
        else:
            self.query = "event " + button + " handle_" + button if button else "format"
        self.describe()

    def describe(self):
        self.binding = False
        self.exception = False
        self.title = f"{self.project.name}    /    {self.page}"
        self.report = "输入命令可预览变更，应用前会再次核对文件版本。\n\nreplace 旧文字 新文字\nselect page Settings.gui\nselect configuration Debug\nselect target design\nselect sdk installed\nselect host /path/to/simple-app-host\nselect preview_host /path/to/preview\n\n新建时在上方输入空目录路径，选择语言与模板。"
        self.status = "设计和预览不会运行项目脚本。请仅运行受信任的项目。"

    @action
    def set_root(self, value: str):
        self.root = value

    @guarded
    def dispatch_open(self, path):
        self.open_folder(Path(path).expanduser().resolve())

    def open_folder(self, root):
        if self.task:
            raise ValueError("发布进行中，请先等待或取消")
        if not root.is_dir():
            raise ValueError("目录不存在")
        page = (
            projects.load(Plan(root))["page"]
            if (root / projects.CONFIG).exists()
            else "Main.gui"
        )
        self.paused = self.located = False
        self.leave_live()
        self.project = root
        self.root = str(root)
        self.page = page
        self.last = self.plan = self.reverse = None
        self.ready = self.undoable = False
        self.describe()
        projects.remember(root)

    @guarded
    def dispatch_workspace(self, op):
        if op == "toggle":
            self.managing = not self.managing
            if not self.managing:
                self.describe()
                return
        path = STATE / "projects.json"
        roots = (
            [Path(r) for r in json.loads(path.read_bytes())] if path.exists() else []
        )
        if op == "pin":
            projects.load(Plan(self.project))
            if self.project not in roots:
                roots.append(self.project)
        elif op == "drop" and self.project in roots:
            roots.remove(self.project)
        elif op == "next" or op.startswith("use "):
            if not roots:
                raise ValueError("先将工程加入工作区")
            if op == "next":
                index = (
                    (roots.index(self.project) + 1) % len(roots)
                    if self.project in roots
                    else 0
                )
            else:
                index = int(op.split()[1]) - 1
                if not 0 <= index < len(roots):
                    raise ValueError("项目编号超出范围")
            self.open_folder(roots[index])
        if op in ("pin", "drop"):
            atomic(path, dump(list(map(str, roots))))
        self.title = "工作区    /    " + self.project.name
        self.report = (
            "\n".join(
                f"{i}    {'●' if root == self.project else '○'}    {root}"
                for i, root in enumerate(roots, 1)
            )
            or "尚未加入项目。打开目录后点「加入当前」。"
        )
        self.status = "use 编号 切换项目    移出只更新工作区，不删除项目文件"

    @guarded
    def dispatch_inventory(self):
        plan = Plan(self.project)
        cfg = projects.load(plan)
        app = json.loads(plan.read("app.json"))
        rows = projects.assets(plan)["files"]
        resources = {r["source"] for r in rows}
        lines = [
            f"{cfg['kind']}    {cfg['configuration']}    {cfg['target']}    {cfg['page']}",
            "SDK    " + projects.sdk_directory(cfg),
            "工具链    " + (cfg.get("toolchain") or "CMake / Ninja · 当前环境"),
            "模块    " + app.get("module", {}).get("file", "无"),
            "页面    " + ", ".join(cfg["pages"]),
            "select sdk installed    select toolchain 文件    select page 页面",
            "include 相对路径    exclude 相对路径    带空格路径请加双引号",
            "资源    " + str(len(rows)) + " 项",
            *(r["path"] + "    ←    " + r["source"] for r in rows),
            "其他文件",
        ]
        for base, folders, files in os.walk(self.project):
            folders[:] = sorted(
                d for d in folders if not d.startswith((".", "build-", "__pycache__"))
            )
            for file in sorted(files):
                rel = (Path(base) / file).relative_to(self.project).as_posix()
                if rel not in resources:
                    lines.append(rel)
        self.title = "工程清单    /    " + self.project.name
        self.report = "\n".join(lines)
        self.status = "排除仅移出资源清单    通过检查配置核对依赖"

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
        self.style = "2    模板    " + projects.STYLES[layout]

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
                file.suffix
                not in (".py", ".lua", ".hpp", ".cpp", ".h", ".cc", ".c", ".gui")
                or any(d.startswith((".", "build")) for d in rel.parts[:-1])
                or not file.is_file()
            ):
                continue
            text = plan.read(str(rel))
            if kind == "code":
                if file.suffix != ".gui":
                    plan.put(str(rel), pattern.sub(self.replacement, text))
                continue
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
        if kind == "code":
            return self.preview(plan)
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
        if text.startswith("use "):
            return self.dispatch_workspace(text)
        if text.startswith("inspect "):
            self.control_name = text[8:].strip()
            self.dispatch_run()
            return
        if text.startswith("release "):
            _, key, value = text.split(" ", 2)
            options = {
                "target": ("windows-x64",),
                "data": ("shared", "fresh"),
                "logs": ("full", "summary"),
            }
            if key in options and value not in options[key]:
                raise ValueError(key + " 仅支持 " + "、".join(options[key]))
            if key not in options and key not in (
                "version",
                "output",
                "runtime",
                "python",
                "plan",
                "observe",
                "packages",
                "imports",
            ):
                raise ValueError("未知发布字段 " + key)
            plan, profile, _ = release.settings(self.project)
            if key == "version":
                release.name(value)
            profile[key] = value.split(";") if key in ("runtime", "imports") else value
            plan.put(release.PROFILE, dump(profile))
            return self.preview(plan)
        if text.startswith(
            ("select sdk ", "select toolchain ", "include ", "exclude ")
        ):
            count = 2 if text.startswith("select ") else 1
            op, *args = text.split(" ", count)
            args[-1] = args[-1].strip('"')
        else:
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
        if self.task:
            raise ValueError("发布进行中，请先等待或取消")
        self.reverse = self.plan.apply()
        if self.plan.root != self.project:
            self.leave_live()
            self.last = None
        self.project = self.plan.root
        self.root = str(self.project)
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
        if self.task:
            raise ValueError("发布进行中，请先等待或取消")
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
        if self.building or self.closing:
            return
        self.prepare_live()

    def prepare_live(self):
        plan = Plan(self.project)
        cfg = projects.load(plan)
        app = json.loads(plan.read("app.json"))
        desktop = app["script"].get("desktop")
        if (len(app["windows"]) != 1 or desktop) and not app["script"].get("live"):
            raise ValueError("多窗口项目需声明 script.live")
        host = projects.check(plan, cfg)
        manifest = projects.assets(plan)
        build = None
        if cfg["kind"] == "mixed":
            if (
                not app["script"].get("live")
                or app.get("module", {}).get("file") != projects.MODULE
            ):
                raise ValueError("混合联调需要带 script.live 的项目和 Studio 服务模块")
            inputs = NativeBuild.inputs(self.project, cfg, app)
            build = next(
                (
                    b
                    for b in reversed(self.builds)
                    if b.inputs == inputs and b.child.poll() == 0 and b.binary.is_file()
                ),
                None,
            )
            if not build:
                self.liveConfirm = False
                self.drop_candidate()
                for previous in self.builds.copy():
                    if not any(
                        session and session.build is previous
                        for session in (self.live, self.backup)
                    ):
                        previous.cleanup()
                        self.builds.remove(previous)
                self.build_number += 1
                build = NativeBuild(inputs, self.build_number)
                self.builds.append(build)
                self.livePanel = self.building = True
                self.nativeStatus = f"正在构建 C++ #{build.number}"
                self.liveJump = self.liveFailed = False
                self.serviceResult = ""
                self.liveState = "构建中"
                self.liveFiles = "native"
                if not self.live:
                    self.liveIdentity = self.project.name
                    self.liveSaved = self.liveActive = self.liveDuration = "—"
                self.status = "在独立目录构建    " + str(build.log)
                self.after(200, self.build_tick)
                return
            self.nativeStatus = f"C++ #{build.number}    构建耗时 {build.elapsed}"
        elif cfg["kind"] not in ("python", "lua") or app["script"].get("services"):
            raise ValueError("请使用脚本工程或混合账本")
        if not desktop:
            app["windows"][0]["page"] = cfg["page"]
        live = LiveSession(self.project, app, manifest, build)
        live.host = host
        if self.live and self.live.rules:
            self.drop_candidate()
            self.next_live = live
            self.liveConfirm = True
            self.refresh_live()
            if build:
                self.nativeStatus = f"C++ #{build.number} 已就绪    确认后重启"
            self.status = "重启将使用本次快照    " + (
                "Lua 记录仅在本次会话内有效"
                if live.desktop and live.extension == ".lua"
                else ("未保存输入可另存为草稿" if live.desktop else "重新开始采集")
            )
            return
        self.start_live(live)

    def build_tick(self):
        if not self.building:
            return
        build = self.builds[-1]
        if build.child.poll() is None:
            self.after(200, self.build_tick)
            return
        self.building = False
        error = build.result()
        if not error:
            try:
                self.prepare_live()
                return
            except (OSError, ValueError, KeyError) as exc:
                error = str(exc)
        self.nativeStatus = f"C++ #{build.number} 构建失败    {build.elapsed}"
        self.liveIssue = error
        self.liveFailed = True
        self.live_position = build.position
        self.liveJump = self.live_position is not None
        self.liveFiles = build.position[0] if build.position else "native"
        self.liveState = "构建失败"
        self.status = "请修复后重新构建    " + str(build.log)

    def drop_candidate(self):
        if self.next_live:
            self.next_live.folder.cleanup()
            self.next_live = None

    @guarded
    def dispatch_restart(self, choice):
        if not self.liveConfirm or not self.live or self.closing:
            return
        if choice == "cancel":
            self.live.restart = ""
            (self.live.root / ".studio-draft").unlink(missing_ok=True)
            self.drop_candidate()
            self.liveConfirm = False
            self.nativeStatus = "已取消重启" if self.live.build else ""
            self.status = "已取消重启，当前窗口继续运行"
            return
        if self.live.revoked:
            if choice == "save":
                raise ValueError("联调已撤销，请在原窗口保存，或选择放弃后重启")
            live, self.next_live = self.next_live, None
            self.start_live(live)
            return
        self.live.draft = None
        self.live.restart = choice
        if self.live.desktop:
            (self.live.root / ".studio-draft").touch()
        else:
            self.live.draft = {"data": {}}
        self.status = "正在等待当前操作和输入完成"

    @guarded
    def dispatch_recover(self):
        if self.backup and not self.live and not self.building:
            self.start_live(self.backup)

    def start_live(self, live):
        host = live.host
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
            if live is not self.backup:
                live.folder.cleanup()
            self.canRecover = self.backup is not None
            self.livePanel = True
            self.liveState = "启动失败"
            raise
        self.live = live
        self.hasDraft = live.desktop
        self.serviceResult = ""
        self.liveActivity = "等待宿主" if live.rules else "单窗口脚本"
        self.showRules = bool(live.rules)
        self.showService = bool(live.build)
        self.canRecover = False
        self.trace.live = self.live_event
        self.livePanel = self.liveRunning = True
        language = "Python" if live.extension == ".py" else "Lua"
        self.liveIdentity = (
            f"{self.project.name}    /    {language}    /    PID {self.process.pid}"
        )
        if live.build:
            self.liveIdentity += f"    /    C++ #{live.build.number}"
        self.nativeStatus = (
            "已恢复快照    重启以加载项目修改"
            if live.recovered
            else (
                f"C++ #{live.build.number}    构建耗时 {live.build.elapsed}"
                if live.build
                else ""
            )
        )
        self.refresh_live()
        self.status = (
            "恢复版不会同步源文件或重放操作"
            if live.recovered
            else "联调仅同步已保存的文件    返回项目后清理构建目录"
        )

    def live_event(self, row):
        if not self.live or row.get("session") != self.live.session:
            return
        if row.get("state") == "activity":
            task = {
                "waiting": "业务动作执行中",
                "dialog": "等待对话框关闭",
                "composing": "正在输入",
            }.get(row["task"], row["task"] or "空闲")
            draft = "无草稿"
            if row["window"] and row["draftBytes"]:
                draft = f"{row['window']} 草稿 {row['draftBytes']} 字节"
            self.liveActivity = f"任务    {task}        {draft}"
        elif row.get("state") == "draft":
            self.live.draft = row
        elif self.live.receive(row):
            if self.live.active and self.backup:
                if self.backup is not self.live:
                    self.backup.folder.cleanup()
                self.backup = None
            self.refresh_live()

    def refresh_live(self):
        live = self.live
        with self.update():
            self.serviceResult = ""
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
    def dispatch_service(self, request):
        if not self.live:
            return
        if request == "log":
            self.serviceResult = ""
            return
        try:
            self.serviceResult = service_call(
                self.trace.services, request, self.live.extension == ".lua"
            )
        except ValueError as error:
            self.serviceResult = "无法生成调用    " + str(error)

    @guarded
    def dispatch_live_edit(self, kind):
        if self.live:
            if kind == "rules":
                self.edit(self.live.sources[self.live.rules])
            else:
                self.edit("native/service.cpp")

    @guarded
    def dispatch_live_source(self):
        if not self.liveJump:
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
            self.drop_candidate()
            self.stop_process()
            self.liveConfirm = False
            self.showRules = self.showService = False
            self.serviceResult = ""
            self.liveState = "已停止"
            self.liveRunning = False
            self.status = "联调已停止    返回项目后清理构建目录"
        else:
            self.leave_live()

    def leave_live(self):
        if self.live:
            self.stop_process()
        self.cleanup_live()
        self.showRules = self.showService = False
        self.canRecover = self.building = False
        self.nativeStatus = ""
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
                "--inspect-control",
                self.control_name,
                *(["--wait-for-job"] if os.name == "nt" else []),
            ],
            managed=os.name == "nt",
        )

    @guarded
    def dispatch_debug(self, text):
        parts = text.split(maxsplit=2)
        if not parts or not parts[0].isidentifier():
            raise ValueError("输入 Python 或 Lua 动作名、可选断点行和 JSON 参数数组")
        line = int(parts[1]) if len(parts) > 1 else 0
        args = json.loads(parts[2]) if len(parts) > 2 else []
        if not isinstance(args, list) or line < 0:
            raise ValueError('例如 edit 44 ["2"]')
        entry = json.loads(Plan(self.project).read("app.json"))["script"]["entry"]
        if not entry.endswith((".py", ".lua")):
            raise ValueError("动作调试需要 Python 或 Lua 模型")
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
        self.status = "正在调试动作    " + parts[0]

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
            if self.run_job:
                import win32gui
                import win32job
                import win32process

                children = win32job.QueryInformationJobObject(
                    self.run_job, win32job.JobObjectBasicProcessIdList
                )

                def close(hwnd, _):
                    pid = win32process.GetWindowThreadProcessId(hwnd)[1]
                    if pid in children and win32gui.IsWindowVisible(hwnd):
                        win32gui.PostMessage(hwnd, 0x10, 0, 0)
                    return True

                win32gui.EnumWindows(close, None)
                try:
                    self.process.wait(timeout=4)
                except sp.TimeoutExpired:
                    win32job.TerminateJobObject(self.run_job, 1)
            elif self.live and not self.live.revoked:
                (self.live.root / ".studio-close").touch()
                try:
                    self.process.wait(timeout=4)
                except sp.TimeoutExpired:
                    self.process.terminate()
            else:
                self.process.terminate()
            self.process.wait(timeout=6)
        if self.run_job:
            self.run_job.Close()
            self.run_job = None
        self.process = None
        if self.log:
            self.reader.close()
            self.log.close()
            Path(self.log.name).unlink()
            self.log = None
        if self.live:
            self.trace.live = None
            if self.live is not self.backup:
                self.live.folder.cleanup()
            self.live = None
            self.closing = False

    def start_process(self, cmd, entry="", managed=False):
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
                creationflags=sp.CREATE_NO_WINDOW if managed else 0,
                stdin=sp.PIPE if entry or managed else None,
                stdout=self.log,
                stderr=sp.STDOUT,
                cwd=self.project if entry else None,
            )
            if managed:
                with self.process.stdin as pipe:
                    self.run_job = release.process_job(
                        Path(self.log.name).name, self.process
                    )
                    pipe.write(b"1")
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
        if self.live and code is None and not self.closing:
            if self.live.sync():
                self.refresh_live()
            if self.live.build and not (
                self.live.recovered
                or self.building
                or self.liveConfirm
                or self.live.revoked
            ):
                try:
                    changed = self.live.native_changes()
                except OSError as exc:
                    changed = "无法读取原生源码"
                    self.status = str(exc)
                if changed:
                    self.nativeStatus = changed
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
                    (self.live.root / ".studio-close").touch()
                    self.closing = True
                    self.liveConfirm = False
                    self.status = (
                        "草稿已另存    " + str(path) if path else "正在关闭旧宿主"
                    )
                except (OSError, ValueError, KeyError) as exc:
                    if self.live:
                        self.live.restart = ""
                    self.status = "无法重启    " + str(exc)
            self.schedule_poll()
            return
        if self.closing and code == 0:
            if self.live.build and self.live.active:
                self.live.checkpoint()
                self.backup = self.live
            live, self.next_live = self.next_live, None
            status = self.status
            self.stop_process()
            try:
                self.start_live(live)
                if status.startswith("草稿已另存"):
                    self.status = status
            except OSError as exc:
                self.status = "启动失败    " + str(exc)
            return
        if self.live:
            self.drop_candidate()
            self.showRules = self.showService = False
            self.canRecover = self.backup is not None
            self.liveRunning = self.liveConfirm = False
            self.liveIdentity = self.project.name + "    /    无运行进程"
            self.serviceResult = ""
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
        self.cleanup_live()

    def cleanup_live(self):
        self.drop_candidate()
        if self.backup:
            self.backup.folder.cleanup()
            self.backup = None
        for build in self.builds:
            build.cleanup()
        self.builds.clear()
        self.build_number = 0
