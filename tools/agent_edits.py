"""Local review of saved-file replacements and explicit GUI creation."""

import ast
import json
import secrets

from agent_project import Project
from authoring import local, parse, splice


def checked_project(root, scope, files, connected, created=()):
    project = Project(root, scope)
    if connected and not project.snapshot["connected"]:
        raise ValueError("工作台连接已断开，请恢复连接后再试")
    for name in files:
        if name in created:
            path = local(project.root, name)
            if (
                scope
                or path.suffix != ".gui"
                or "\\" in name
                or any(
                    part.startswith((".", "build"))
                    or part in ("node_modules", "__pycache__")
                    for part in path.relative_to(project.root).parts
                )
            ):
                raise ValueError("只允许在项目会话新建项目内 GUI 文件")
        elif name not in project.files:
            raise ValueError("修改目标不在本轮授权的文件中")
        if not connected and project.snapshot.get("documents", {}).get(name, {}).get(
            "dirty"
        ):
            raise ValueError(f"{name} 有未保存修改，请先处理草稿")
    return project


class Review:
    def __init__(
        self, root, scope, edits, versions, connected, endpoint=None, reference=None
    ):
        if not isinstance(edits, list) or not 1 <= len(edits) <= 64:
            raise ValueError("请一次提交 1 到 64 处修改")
        grouped = {}
        self.created = set()
        for edit in edits:
            if (
                not isinstance(edit, dict)
                or edit.keys() != {"file", "before", "after", "reason"}
                or not all(isinstance(s, str) and "\0" not in s for s in edit.values())
                or not edit["reason"].strip()
                or (edit["before"] and not edit["before"].strip())
            ):
                raise ValueError("每处修改都需要文件名、具体原因、唯一原文和替换内容")
            grouped.setdefault(edit["file"], []).append(edit)
            if edit["before"] == "":
                self.created.add(edit["file"])
        project = checked_project(root, scope, grouped, connected, self.created)
        self.scope = scope
        self.reference = reference
        self.connected = project.snapshot["connected"]
        self.endpoint = project.snapshot.get("endpoint", "")
        self.external = self.connected
        self.candidate = None
        self.phase = "proposed"
        if endpoint is not None and endpoint != self.endpoint:
            raise ValueError("工作台实例已更换，请重新查询")
        self.versions = {name: versions.get(name) for name in grouped}
        self.plan = project.plan
        self.reasons = {}
        self.undo = False
        self.ticket = None
        for name, items in grouped.items():
            if self.connected and not name.endswith(".gui"):
                raise ValueError("连接中的草稿候选只支持 GUI 文件")
            if name in self.created:
                if len(items) != 1 or self.plan.read(name) is not None:
                    raise ValueError(f"新建目标已存在或重复 {name}")
                content = items[0]["after"]
                if not content.strip() or len(content.encode()) > 2 * 1024 * 1024:
                    raise ValueError("新建 GUI 为空或超过 2 MiB")
                try:
                    parse({name: content})
                except ValueError:
                    raise ValueError(f"{name} 修改后未通过语法检查") from None
                self.plan.put(name, content, create=True)
                self.reasons[name] = [items[0]["reason"].strip()]
                continue
            current = project.read(name)
            if versions.get(name) != project.versions[name]:
                raise ValueError(f"{name} 尚未查询或版本已变，请重新查询原文再生成建议")
            original = self.plan.read(name)
            if self.connected:
                self.plan.before[name] = current
                original = current
            elif original is None or original != current:
                raise ValueError(f"{name} 与磁盘不一致，请核对后重载")
            newline = "\r\n" if "\r\n" in original else "\n"
            raw = original.encode()
            ranges = []
            self.reasons[name] = []
            for item in items:
                before, after = (
                    item[key].replace("\r\n", "\n").replace("\n", newline)
                    for key in ("before", "after")
                )
                needle = before.encode()
                start = raw.find(needle)
                end = start + len(needle)
                if start < 0 or start != raw.rfind(needle) or before == after:
                    raise ValueError(f"{name} 原文未唯一匹配或无变化，请提供更多上下文")
                if any(start < b and end > a for a, b, _ in ranges):
                    raise ValueError(f"{name} 修改范围重叠，请合并后再试")
                ranges.append((start, end, after))
                self.reasons[name].append(item["reason"].strip())
            updated = splice(original, ranges)
            if not updated.strip() or len(updated.encode()) > 2 * 1024 * 1024:
                raise ValueError(f"{name} 修改后为空或超过 2 MiB")
            try:
                if name.endswith(".gui"):
                    parse({name: updated})
                elif name.endswith(".json"):
                    json.loads(updated.lstrip("\ufeff"))
                elif name.endswith(".py"):
                    ast.parse(updated.lstrip("\ufeff"))
            except (SyntaxError, ValueError):
                raise ValueError(f"{name} 修改后未通过语法检查") from None
            self.plan.put(name, updated)

    @property
    def targets(self):
        return list(self.plan.after)

    def preview(self):
        if self.external:
            result = parse(
                {},
                workbench=str(self.plan.root),
                expected_endpoint=self.endpoint,
                scope=self.scope,
                inspect=False,
                candidate=(
                    dict(op="show", id=self.candidate)
                    if self.candidate
                    else dict(
                        op="prepare",
                        reference=self.reference,
                        diff="".join(self.plan.diff()),
                        edits=[
                            dict(
                                file=name,
                                before=self.plan.before[name] or "",
                                after=text,
                                version=self.versions.get(name, ""),
                                created=name in self.created,
                            )
                            for name, text in self.plan.after.items()
                        ],
                    )
                ),
            )
            if result.get("error"):
                raise ValueError(result["error"])
            self.candidate = result["id"]
            self.phase = result["phase"]
            return dict(external=True, phase=self.phase, message=result["message"])
        if self.undo:
            project = checked_project(
                self.plan.root, self.scope, self.targets, self.connected, self.created
            )
            self.versions = {}
            for name in self.targets:
                project.read(name)
                self.versions[name] = project.versions[name]
            self.endpoint = project.snapshot.get("endpoint", "")
        self.ticket = secrets.token_urlsafe()
        return {
            "ticket": self.ticket,
            "diff": "".join(self.plan.diff()),
            "connected": self.connected,
            "reasons": self.reasons,
            "undo": self.undo,
        }

    def apply(self, ticket):
        if self.external:
            raise ValueError("请在工作台原生审阅窗口应用草稿或确认保存")
        if not self.ticket or ticket != self.ticket:
            raise ValueError("确认已失效，请重新查看差异")
        self.ticket = None
        project = checked_project(
            self.plan.root, self.scope, self.targets, self.connected, self.created
        )
        if (
            project.snapshot.get("endpoint", "") != self.endpoint
            or self.connected != project.snapshot["connected"]
        ):
            raise ValueError("工作台实例已更换，请重新查询")
        for name in self.targets:
            if name in self.created and not self.undo:
                if local(project.root, name).exists():
                    raise ValueError(f"文件版本冲突 {name}")
                continue
            project.read(name)
            if self.versions.get(name) != project.versions[name]:
                raise ValueError(f"文件版本冲突 {name}")
        self.plan = self.plan.apply()
        self.undo = True
        if self.connected:
            try:
                parse(
                    {},
                    workbench=str(self.plan.root),
                    scope=self.scope,
                    refresh_files=True,
                )
            except (OSError, ValueError):
                return "文件操作已完成，但工作台文件列表未能刷新，请稍后重新读取项目。"
