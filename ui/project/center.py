"""Trusted Studio front end. Project files remain inert until explicit launch."""

import json
import os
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
from authoring import BUILD, Plan, STATE, dump, local, pages_of, parse, references

LIBSIMPLE_ABI = 1
fields = dict(
    root="",
    query="",
    title="",
    report="",
    status="",
    kind="1    语言    Python",
    style="2    模板    空白",
    ready=False,
    binding=False,
    exception=False,
    undoable=False,
    busy=False,
    idle=True,
    dark=os.environ.get("STUDIO_LIGHT") != "1",
)
descriptor = {
    "module_id": "studio.projects",
    "properties": [
        dict(name=k, kind="bool" if isinstance(v, bool) else "string", default=v)
        for k, v in fields.items()
    ],
    "methods": [
        dict(
            name=name,
            callback="dispatch_" + name,
            result="void",
            parameters=(
                [dict(name="text", kind="string")]
                if name in ("open", "inspect", "kind", "layout", "new")
                else []
            ),
        )
        for name in (
            "open",
            "inspect",
            "kind",
            "layout",
            "new",
            "apply",
            "undo",
            "editor",
            "binding",
            "exception",
            "design",
            "run",
            "recent",
            "check",
            "profile",
            "pack",
            "deploy",
            "test",
            "cancel",
            "output",
            "logs",
            "theme",
        )
    ],
}


class Center:
    def __init__(self, host, args):
        self.host = host
        self.set = host.properties.set
        self.task = self.last = None
        self.light = not fields["dark"]
        self.engine = "python"
        self.layout = "blank"
        self.plan = self.reverse = self.process = self.log = None
        self.page = os.environ["STUDIO_PAGE"]

    def on_start(self):
        self.root = Path(os.environ["STUDIO_ROOT"])
        if not self.page:
            self.page = "Main.gui"
            if (self.root / projects.CONFIG).exists():
                try:
                    self.page = projects.load(Plan(self.root))["page"]
                except (ValueError, KeyError, TypeError, OSError):
                    # Keep migration and configuration diagnostics accessible.
                    pass
        self.set("root", str(self.root))
        button = os.environ.get("STUDIO_BUTTON")
        self.set(
            "query", "event " + button + " handle_" + button if button else "format"
        )
        self.describe()

    def describe(self):
        self.set("binding", False)
        self.set("exception", False)
        self.set("title", f"{self.root.name}    /    {self.page}")
        self.set(
            "report",
            "输入命令可预览变更，应用前会再次核对文件版本。\n\nreplace 旧文字 新文字\nselect page Settings.gui\nselect configuration Debug\nselect target design\nselect sdk installed\nselect host /path/to/simple-app-host\nselect preview_host /path/to/preview\n\n新建时在上方输入空目录路径，选择语言与模板。",
        )
        self.set("status", "设计和预览不会运行项目脚本。请仅运行受信任的项目。")

    def dispatch_open(self, path):
        root = Path(path).expanduser().resolve()
        if not root.is_dir():
            raise ValueError("目录不存在")
        self.root = root
        self.page = "Main.gui"
        self.plan = self.reverse = None
        self.set("ready", False)
        self.set("undoable", False)
        self.describe()
        if (root / projects.CONFIG).exists():
            self.page = projects.load(Plan(root))["page"]
            self.describe()
        projects.remember(root)

    def dispatch_recent(self):
        path = STATE / "recent.json"
        self.set(
            "report",
            "\n".join(json.loads(path.read_text())) if path.exists() else "暂无记录",
        )

    def dispatch_kind(self, kind):
        self.engine = kind
        self.set("kind", "1    语言    " + kind)

    def dispatch_layout(self, layout):
        self.layout = layout
        self.set(
            "style",
            "2    模板    "
            + dict(blank="空白", settings="设置", dashboard="仪表盘")[layout],
        )

    def preview(self, plan):
        self.plan = plan
        self.set("ready", bool(plan.after))
        self.set("title", f"变更预览    /    {plan.root.name}")
        diff = "".join(plan.diff())
        if len(diff.encode()) > 200000:
            self.set("ready", False)
            raise ValueError("差异过大，请在命令行核对")
        self.set("report", diff or "没有变更")
        self.set("status", f"共 {len(plan.after)} 个文件待写入")

    def dispatch_new(self, path):
        self.preview(
            projects.change(
                Plan(Path(path).expanduser()), "new", [self.engine, self.layout]
            )
        )

    def dispatch_inspect(self, text):
        if text.startswith("release "):
            _, key, value = text.split(" ", 2)
            if key not in ("version", "output", "runtime", "python", "plan", "observe"):
                raise ValueError("未知发布字段 " + key)
            plan, profile, _ = release.settings(self.root)
            if key == "version":
                release.name(value)
            profile[key] = value.split(";") if key == "runtime" else value
            plan.put(release.PROFILE, dump(profile))
            return self.preview(plan)
        op, *args = shlex.split(text)
        p = Plan(self.root)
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
            self.set("report", "\n".join(hits) or "无匹配")
            self.set("status", f"匹配 {len(hits)} 处")
        else:
            self.preview(projects.change(p, op, args, self.page))

    def dispatch_apply(self):
        if not self.plan:
            return
        self.reverse = self.plan.apply()
        self.root = self.plan.root
        if projects.CONFIG in self.plan.after:
            self.page = projects.load(Plan(self.root))["page"]
        self.set("title", f"{self.root.name}    /    {self.page}")
        self.set("ready", False)
        self.set("undoable", True)
        self.set("status", "已保存    回到已有工作台按 F5 重读")
        projects.remember(self.root)
        if self.plan.jump:
            self.edit(*self.plan.jump)
        self.plan = None

    def dispatch_undo(self):
        if self.reverse:
            self.reverse.apply()
            self.reverse = None
            self.page = (
                projects.load(Plan(self.root))["page"]
                if (self.root / projects.CONFIG).exists()
                else "Main.gui"
            )
            self.set("undoable", False)
            self.describe()
            self.set("status", "已整体撤销")

    def edit(self, name, pos=0):
        file = local(self.root, name)
        offset = len(file.read_text()[:pos].encode())
        sp.Popen([BUILD / "studio-script-editor", file, str(offset)])

    def dispatch_editor(self):
        self.edit(json.loads(Plan(self.root).read("app.json"))["script"]["entry"])

    def dispatch_check(self):
        plan = Plan(self.root)
        cfg = projects.load(plan)
        projects.check(plan, cfg)
        self.set("report", dump(cfg))
        self.set("status", "配置检查通过")

    def dispatch_design(self):
        sp.Popen(
            [os.environ["STUDIO_PYTHON"], "-B", projects.__file__, "design", self.root]
        )

    def jump(self, key):
        if self.root != self.trace.root:
            raise ValueError("项目已切换，请重新运行")
        self.edit(*self.trace.positions[key])

    def dispatch_binding(self):
        self.jump("binding")

    def dispatch_exception(self):
        self.jump("exception")

    def dispatch_run(self):
        polling = self.process is not None
        if polling and self.process.poll() is None:
            self.process.terminate()
            self.process.wait(timeout=6)
        if self.log:
            self.reader.close()
            self.log.close()
            Path(self.log.name).unlink()
        self.trace = Diagnostics(self.root)
        self.offset = 0
        self.set("binding", False)
        self.set("exception", False)
        self.log = tempfile.NamedTemporaryFile(delete=False)
        self.reader = open(self.log.name, "rb")
        self.process = sp.Popen(
            [
                os.environ["STUDIO_PYTHON"],
                "-B",
                projects.__file__,
                "run",
                self.root,
                "--diagnostics",
                "--observe",
                os.environ.get("STUDIO_OBSERVE", ""),
            ],
            stdout=self.log,
            stderr=sp.STDOUT,
        )
        if not polling:
            self.host.timers.after(250, "poll")
        self.set("status", "已启动运行目标    再次点击可重启")

    def poll(self, event):
        if not self.process:
            return
        code = self.process.poll()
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
            if self.root == self.trace.root:
                self.set("report", self.trace.render(code))
                for key in ("binding", "exception"):
                    self.set(key, key in self.trace.positions)
        if code is None:
            self.host.timers.after(300, "poll")
            return
        self.reader.close()
        self.log.close()
        Path(self.log.name).unlink()
        self.log = None
        self.set("status", f"运行目标退出    {code}")
        self.process = None

    def dispatch_theme(self):
        self.light = not self.light
        self.set("dark", not self.light)

    def dispatch_profile(self):
        report, issues = release.describe(self.root)
        self.set("title", "Windows 发布    /    " + self.root.name)
        self.set("report", report)
        self.set(
            "status",
            "请修复列出的文件问题"
            if issues
            else "配置只读预览    仅对可信项目执行打包或回归",
        )

    def start_release(self, action):
        if self.task:
            raise ValueError("发布进行中")
        self.task = release.Release(self.root, action)
        self.last = self.task.folder
        self.set("busy", True)
        self.set("idle", False)
        self.set("status", "正在执行    " + action + "    " + str(self.last))
        self.host.timers.after(150, "release_tick")

    def dispatch_pack(self):
        self.start_release("pack")

    def dispatch_deploy(self):
        self.start_release("deploy")

    def dispatch_test(self):
        self.start_release("test")

    def dispatch_cancel(self):
        if self.task:
            self.task.cancel()
            self.set("status", "正在等待子进程退出")

    def dispatch_output(self):
        os.startfile(release.settings(self.root)[2])

    def dispatch_logs(self):
        if not self.last:
            raise ValueError("本次会话还没有发布日志")
        self.set(
            "report",
            (self.last / "release.log").read_bytes()[-10000:].decode(errors="replace"),
        )
        self.set("status", str(self.last))

    def release_tick(self, event):
        if not self.task.done():
            self.host.timers.after(150, "release_tick")
            return
        task, self.task = self.task, None
        self.set("busy", False)
        self.set("idle", True)
        try:
            status, report = task.result()
            self.set("status", status + "    " + str(task.folder))
            self.set("title", task.root.name + "    /    " + task.action)
            self.set("report", report)
        except (OSError, ValueError, KeyError) as error:
            self.set("status", "读取发布报告失败")
            self.set("report", str(error))

    def on_stop(self, *args):
        if self.task:
            self.task.cancel()
            self.task.child.wait(timeout=6)
        if self.process and self.process.poll() is None:
            self.process.terminate()
            self.process.wait(timeout=6)
        if self.log:
            self.reader.close()
            self.log.close()
            Path(self.log.name).unlink()


def guarded(method):
    def action(self, *args):
        if self.plan and method.__name__ in (
            "dispatch_pack",
            "dispatch_deploy",
            "dispatch_test",
            "dispatch_profile",
        ):
            self.set("status", "有未应用变更    " + ", ".join(self.plan.after))
            return
        if method.__name__ not in ("dispatch_apply", "dispatch_undo", "dispatch_theme"):
            self.plan = None
            self.set("ready", False)
        try:
            method(self, *args)
        except Exception as error:
            self.set("report", str(error))
            self.set("status", "操作未完成，请核对输入或文件版本")
            self.set("ready", False)

    return action


for item in descriptor["methods"]:
    callback = item["callback"]
    setattr(Center, callback, guarded(getattr(Center, callback)))
create = Center
