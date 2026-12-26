"""One explicitly launched, disposable project-center session."""

import re
import shutil
import tempfile
from pathlib import Path

from authoring import atomic, dump, local


class LiveSession:
    def __init__(self, project, app, manifest):
        self.project = project
        self.entry = app["script"]["entry"]
        self.page = app["windows"][0]["page"]
        self.folder = tempfile.TemporaryDirectory(prefix="studio-live-")
        self.root = Path(self.folder.name).resolve()
        self.session = self.root.name
        self.sources = {}
        self.stamps = {}
        self.saved = self.script = 1
        self.active = 0
        self.files = [self.entry, self.page]
        self.changed = {name: 1 for name in self.files}
        self.state = "正在启动"
        self.duration = "—"
        self.issue = ""
        self.position = None
        self.revoked = False
        try:
            files = []
            for row in manifest["files"]:
                name = row["path"]
                target = local(self.root, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                if name == "app.json":
                    target.write_text(dump(app))
                else:
                    source = local(project, row["source"])
                    if name.endswith(".gui") or name == self.entry:
                        self.sources[name] = row["source"]
                        self.stamps[name] = self.stamp(source)
                    target.write_bytes(source.read_bytes())
                files.append(dict(path=name, source=name))
            if not all(name in self.sources for name in self.files):
                raise ValueError("联调清单缺少入口脚本或页面")
            (self.root / "assets.json").write_text(dump(dict(files=files)))
            (self.root / ".studio-live").touch()
        except Exception:
            self.folder.cleanup()
            raise

    @staticmethod
    def stamp(path):
        stat = path.stat()
        return stat.st_mtime_ns, stat.st_size, stat.st_ino

    def sync(self):
        if self.revoked:
            return False
        if not (self.root / ".studio-live").is_file():
            self.revoked = True
            self.state = "正在撤销"
            self.issue = ""
            self.position = None
            return True
        try:
            paths = {k: local(self.project, v) for k, v in self.sources.items()}
            stamps = {k: self.stamp(v) for k, v in paths.items()}
            changed = [k for k, v in stamps.items() if self.stamps[k] != v]
            if not changed and self.state != "同步失败":
                return False
            version = self.saved + 1
            dest = self.root / ".studio-updates" / str(version)
            # The host only opens published versions. A partial copy is retried.
            for name, source in paths.items():
                target = local(dest, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(source.read_bytes())
            if any(self.stamp(v) != stamps[k] for k, v in paths.items()):
                return False
            script = version if self.entry in changed else self.script
            updates = self.changed | {name: version for name in changed}
            files = list(updates) or self.files
            atomic(
                self.root / ".studio-version",
                dump(dict(version=version, script=script, files=files)),
            )
        except (OSError, ValueError) as error:
            self.state = "同步失败"
            self.duration = "—"
            self.issue = str(error)
            self.position = None
            return True
        self.saved, self.script, self.stamps = version, script, stamps
        self.files, self.changed = files, updates
        self.issue, self.position, self.duration = "", None, "—"
        self.state = "已保存"
        return True

    def receive(self, row):
        if row.get("session") != self.session:
            return False
        version = row.get("version")
        state = row.get("state")
        if state == "revoked":
            self.folder.cleanup()
            self.revoked = True
            self.state = "已撤销"
            self.issue, self.position = "", None
            return True
        if (
            self.revoked
            or type(version) is not int
            or not self.active < version <= self.saved
        ):
            return False
        if state == "applied":
            self.active = version
            self.changed = {k: v for k, v in self.changed.items() if v > version}
            if self.changed:
                self.files = list(self.changed)
        if state in ("applied", "rejected", "received", "waiting"):
            # Keep the currently mounted files and every not-yet-consumed version.
            updates = self.root / ".studio-updates"
            if updates.is_dir():
                for folder in updates.iterdir():
                    if (
                        folder.name.isdecimal()
                        and int(folder.name) < version
                        and int(folder.name) != self.active
                    ):
                        shutil.rmtree(folder, ignore_errors=True)
        if version != self.saved or self.state == "同步失败":
            return state == "applied"
        if state in ("received", "waiting"):
            self.state = "等待动作结束" if state == "waiting" else "宿主已接收"
            return True
        if state not in ("applied", "rejected"):
            return False
        self.duration = f"{row['duration_ns']/1e6:.1f} ms"
        if state == "applied":
            self.state = "已生效"
            return True
        self.state = "更新失败"
        source = row.get("source") or {}
        name = source.get("file", "").replace("\\", "/")
        name = name.removeprefix("application:").lstrip("/")
        target = max(
            (f for f in self.sources if name == f or name.endswith("/" + f)),
            key=len,
            default=self.entry,
        )
        message = row.get("message", "")
        line = source.get("line", 0)
        file = self.sources[target]
        self.position = file, line, source.get("column", 1)
        message = message.replace(str(self.root) + "/", "")
        message = re.sub(r"(?:\.\.\.[^\n]*?/)?[.]studio-updates/\d+/", "", message)
        self.issue = (
            file
            + (f" · 第 {line} 行" if line else "")
            + "\n"
            + message.replace(str(self.root), "项目")[:2000]
        )
        return True
