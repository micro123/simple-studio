"""Windows release actions for the trusted Studio project center."""

import json
import os
from pathlib import Path
import subprocess as sp
import tempfile

from authoring import BUILD, INSTALLED, ROOT, Plan, atomic, dump
import studio_project as projects
from studio_ci import name

if not INSTALLED and (BUILD / "modules").is_dir():
    import site

    site.addsitedir(str(BUILD / "modules"))

PROFILE = "windows-x64.json"


def settings(root):
    plan = Plan(root)
    profile = json.loads(
        plan.read(PROFILE) or (ROOT / "examples" / PROFILE).read_bytes()
    )
    if profile["target"] != "windows-x64":
        raise ValueError("仅支持 windows-x64")
    name(profile["version"])
    out = (root / profile.get("output", "build-release-windows")).resolve()
    return plan, profile, out


def describe(root):
    plan, profile, out = settings(root)
    cfg = projects.load(plan)
    app = json.loads(plan.read("app.json"))
    issues = []
    try:
        projects.check(plan, cfg)
    except ValueError as exc:
        issues.append(str(exc))
    if cfg["configuration"] != "Release":
        issues.append("发布需切换到 Release")
    for key in ("packages", "plan"):
        if profile.get(key):
            path = root / profile[key]
            if not (path.is_dir() if key == "packages" else path.is_file()):
                issues.append("缺少 " + key + " " + str(path))
    for path in profile.get("runtime", []):
        if not Path(os.path.expandvars(path)).is_dir():
            issues.append("缺少运行库目录 " + path)
    rows = projects.assets(plan)["files"]
    script = app.get("script", {})
    python = script.get("entry", "").endswith(".py")
    home = Path(
        os.path.expandvars(
            profile.get(
                "python", str(Path(os.environ.get("STUDIO_PYTHON", "python")).parent)
            )
        )
    )
    if (
        app.get("script", {}).get("entry", "").endswith(".py")
        and not (home / "python.exe").is_file()
    ):
        issues.append("缺少解释器 " + str(home / "python.exe"))
    return (
        f"""{app["applicationId"]}   /   {cfg["kind"]}   /   {cfg["page"]}   {app.get("script", {}).get("entry", "")}
{profile["target"]}    v{profile["version"]}    {cfg["configuration"]}
解释器    {home if python else "无需外部 Python"}
运行库    {", ".join(profile.get("runtime", [])) or "自动收集"}
模块    {app.get("module", {}).get("file", "无")}    服务    {", ".join(script.get("services", [])) or "无"}
资源    {len(rows)} 项    数据    {profile.get("data", "shared")}    日志    {profile.get("logs", "full")}
输出    {out}
回归计划    {profile.get("plan", "未指定")}
{chr(10).join(issues) or "文件检查通过。打包前请保存所有编辑器中的更改。"}

在上方预览命令，再应用变更。支持 release version 1.0.1、release target windows-x64、release data shared 或 fresh、release logs full 或 summary。
可设置 output、python、packages、plan、observe，runtime 与 imports 用分号分隔。
通过 include 文件、exclude 文件管理资源，add-native 添加模块。
导入    {", ".join(profile.get("imports", [])) or "自动检测"}    包    {profile.get("packages", "默认")}
资源明细
{chr(10).join(row["path"] + "    ←    " + row["source"] for row in rows)}""",
        issues,
    )


def process_job(name, child):
    import win32api
    import win32job

    job = win32job.CreateJobObject(None, name)
    key = win32job.JobObjectExtendedLimitInformation
    info = win32job.QueryInformationJobObject(job, key)
    info["BasicLimitInformation"]["LimitFlags"] |= (
        win32job.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    )
    win32job.SetInformationJobObject(job, key, info)
    handle = win32api.OpenProcess(0x0101, False, child.pid)
    try:
        win32job.AssignProcessToJobObject(job, handle)
    finally:
        handle.Close()
    return job


class Release:
    def __init__(self, root, action):
        _, profile, out = settings(root)
        self.root = root
        self.action = action
        self.cancelled = False
        self.succeeded = False
        self.latest = out / "latest.txt"
        if action == "pack":
            _, issues = describe(root)
            if issues:
                raise ValueError("\n".join(issues))
        else:
            if not self.latest.is_file():
                raise ValueError("请先成功打包")
            archive = out / self.latest.read_text(encoding="utf8") / "application.zip"
            if action == "test" and not profile.get("plan"):
                raise ValueError("请先设置 release plan 回归计划路径")
        out.mkdir(parents=True, exist_ok=True)
        self.folder = Path(tempfile.mkdtemp(prefix=action + "-", dir=out))
        dest = self.folder / "result"
        if action == "pack":
            snapshot = self.folder / PROFILE
            snapshot.write_text(dump(profile), encoding="utf8")
            args = ["pack", root, snapshot]
        else:
            args = ["deploy", archive, "--version", profile["version"]]
            if action == "test":
                args.extend(
                    [
                        "--restart",
                        "--plan",
                        root / profile["plan"],
                        "--observe",
                        profile.get("observe", ""),
                    ]
                )
        self.log = self.folder / "release.log"
        with self.log.open("wb") as log:
            self.child = sp.Popen(
                [
                    os.environ["STUDIO_PYTHON"],
                    "-X",
                    "utf8",
                    "-B",
                    ROOT / "tools/release_panel.py",
                    *args,
                    "--out",
                    dest,
                ],
                stdin=sp.PIPE,
                stdout=log,
                stderr=sp.STDOUT,
                creationflags=sp.CREATE_NO_WINDOW,
            )
        # The worker waits for this byte before it can start any descendant.
        with self.child.stdin as pipe:
            self.job = process_job(self.folder.name, self.child)
            pipe.write(b"1")

    def cancel(self):
        import win32job

        win32job.TerminateJobObject(self.job, 1)
        self.cancelled = True

    def done(self):
        import win32job

        return (
            self.child.poll() is not None
            and not win32job.QueryInformationJobObject(
                self.job, win32job.JobObjectBasicAccountingInformation
            )["ActiveProcesses"]
        )

    def result(self):
        dest = self.folder / "result"
        status = dest / "status.json"
        if self.cancelled:
            return "已取消，子进程均已退出", str(self.log)
        if not status.exists():
            return "发布进程失败", self.log.read_bytes()[-4000:].decode(
                errors="replace"
            )
        report = json.loads(status.read_bytes())
        success = report["status"] == "pass" and self.child.returncode == 0
        self.succeeded = success
        if self.action == "pack" and success:
            atomic(self.latest, self.folder.name + "/result")
        lines = [
            str(dest),
            report.get("version", ""),
            report.get("sha256", ""),
            report.get("message", ""),
        ]
        for i, run in enumerate(report.get("runs", []), 1):
            lines.append(f"{run['image']}   {run['sha256']}")
            for step in run.get("steps", []):
                lines.append(
                    f"第 {i} 轮    {step['status']}    {step['op']}    {step['id']}"
                )
            cases = dest / f"run-{i}/results/results.json"
            if cases.exists():
                for case in json.loads(cases.read_bytes())["cases"]:
                    lines.append(
                        f"{case['id']}   {case['status']}   {case['source']}   {case['message']}"
                    )
        return ("发布成功" if success else "失败位置    " + report["stage"]), "\n".join(
            lines
        )


if __name__ == "__main__":
    import sys

    if sys.stdin.buffer.read(1) == b"1":
        from studio_release import main

        sys.exit(main())
    sys.exit(1)
