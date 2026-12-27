"""Read the host's line protocol without seeking its output stream."""

from collections import deque
import json
import re

from authoring import local


class Diagnostics:
    def __init__(self, root):
        self.root = root
        self.lines = deque(maxlen=36)
        self.positions = {}
        self.location = None
        self.values = {}
        self.error = ""
        self.command = "等待命令"
        self.command_busy = False
        self.partial = b""
        self.live = None
        self.services = {}
        self.started = False
        self.debug_entry = ""
        self.controls = {}
        self.stack = ""
        self.paused = False

    def position(self, key, file, line, col=1):
        name = file.removeprefix("application:").lstrip("/")
        try:
            lines = local(self.root, name).read_text().splitlines(keepends=True)
            if 0 < line <= len(lines):
                self.location = (name, line)
                self.positions[key] = (
                    name,
                    len("".join(lines[: line - 1])) + max(0, col - 1),
                )
        except (ValueError, OSError):
            pass

    def feed(self, data, done=False):
        parts = (self.partial + data).split(b"\n")
        self.partial = b"" if done else parts.pop()[-65536:]
        for part in parts:
            line = re.sub(r"\x1b\[[0-9;]*m", "", part.decode(errors="replace")).strip()
            if not line:
                continue
            if self.debug_entry and line.startswith("STUDIO_DEBUG "):
                row = json.loads(line[13:])
                self.started = True
                self.paused = row.get("paused", False)
                self.stack = "  ←  ".join(
                    f"{fn} {file}:{line}" for file, line, fn in row["stack"]
                )
                self.position("debug", row["file"], row["line"])
                if row["reason"] != "暂停" and "debug" in self.positions:
                    self.positions["exception"] = self.positions["debug"]
                self.command = f"{row['reason']}    {row['file']}:{row['line']}    {row['function']}"
                self.values = row["values"]
                continue
            if not line.startswith("STUDIO "):
                self.lines.appendleft(line.partition(" message=")[-1][:1500])
                continue
            try:
                row = json.loads(line[7:])
            except ValueError:
                continue
            if not isinstance(row, dict):
                continue
            kind = row.get("kind")
            if kind == "live" and self.live:
                self.live(row)
            elif kind == "service":
                self.services[row["name"]] = row
            elif kind == "control":
                lines = []
                for node in row["nodes"]:

                    def color(key):
                        return "#" + "".join(f"{round(v * 255):02x}" for v in node[key])

                    at = node["source"]
                    geometry = (
                        " × ".join(f"{v:g}" for v in node["layout"])
                        if node["layout"]
                        else "待布局"
                    )
                    lines.append(
                        f"窗口 {row['window']}    {node['type']} {row['name']}    {at['file']}:{at['line']}"
                    )
                    lines.append(
                        f"位置与大小 dp  {geometry}    字号 {node['font']:g}    前景 {color('foreground')}    背景 {color('background')}"
                    )
                    for item in node["bindings"]:
                        state = (
                            "异常"
                            if item["error"]
                            else "编辑中"
                            if item["blocked"]
                            else "活动"
                            if item["active"]
                            else "停用"
                        )
                        lines.append(
                            f"{item['property']} ← {', '.join(item['depends'])}    {state}    求值 {item['evaluations']} 次"
                        )
                if row["truncated"]:
                    lines.append("控件快照被截断")
                self.controls[row["window"]] = "\n".join(lines)
            elif kind == "frame":
                self.started = True
            elif kind in ("binding", "script"):
                self.positions.clear()
                source = row.get("source") or {}
                self.error = "绑定错误" if kind == "binding" else "脚本异常"
                if source.get("line"):
                    self.position(
                        "binding", source["file"], source["line"], source["column"]
                    )
                    self.error += f"    {source['file']}:{source['line']}"
                message = row["message"]
                self.error += "\n" + message[:3500]
                for file, number in re.findall(
                    r"([-\w./]+[.](?:py|lua)):(\d+)", message
                ):
                    self.position("exception", file.lstrip("/"), int(number))
            elif kind == "property":
                self.values[row["name"]] = row["value"]
            elif kind == "command":
                self.command_busy = row["busy"]
                self.command = "命令执行中" if self.command_busy else "命令已结束"
            elif kind == "callback":
                result = "失败" if row["failed"] else "完成"
                self.lines.appendleft(
                    f"{row['name']}    {result}    执行 {row['duration_ns'] / 1e6:.3f} ms    排队 {row['queue_ns'] / 1e6:.3f} ms"
                )
                if row.get("logs_dropped"):
                    self.lines.appendleft(f"累计丢失 {row['logs_dropped']} 条日志")
                if row["missing"]:
                    self.lines.appendleft(f"缺失 {row['missing']} 条回调记录")

    def render(self, code):
        command = self.command
        if self.debug_entry and code == 0:
            command = (
                "动作完成    最后暂停位置" if self.started else "动作完成，未命中断点"
            )
            if self.started:
                command += self.command.removeprefix("暂停")
        items = [
            command,
            *([self.stack] if self.stack else []),
            *(
                [value for value in self.controls.values() if value]
                or (["未找到具名控件"] if self.controls else [])
            ),
            "    ".join(f"{k} = {v}" for k, v in self.values.items()),
        ]
        if code and not self.started and not self.error:
            items.insert(0, "宿主启动失败")
        if self.error:
            items.extend([self.error, ""])
        return "\n".join([*items, *self.lines])[:12000]
