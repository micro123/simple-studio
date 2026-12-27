"""Studio's read-only MCP stdio server. Only exposes the launch snapshot."""

import json
import os
import sqlite3
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(os.environ["STUDIO_BUILD"]) / "simple-agent/app"))
from knowledge import lookup, tool, STRING, TOOLS as SDK_TOOLS

HELP = {
    "designer": "在设计器的控件树选择目标，右侧属性表按名称过滤。F2 重命名，右键可包裹、移动或转到定义。Ctrl+Z 撤销，Ctrl+S 保存。F7 预览。",
    "project": "Ctrl+Alt+P 打开项目中心。选择目录、语言和模板，预览新项目并应用。在工程管理中检查文件、SDK 和依赖，发布配置中检查版本、架构、数据、日志与回归计划。",
    "navigation": "Ctrl+P 快速打开，Ctrl+Shift+P 搜索命令，Ctrl+Shift+F 项目查找。Ctrl+Alt+G 停靠或归还工具箱和控件树。",
    "assistant": "在控件树、源码、属性、绑定、事件、画布或调试输出右键询问。勾选查询可读未保存版本。项目会话另可单独授权诊断，含日志和调试变量。勾选「生成修改建议」可起草修改，查看原因和差异后在本机确认写入。",
    "debug": "命令面板打开动作调试，输入动作、断点行和 JSON 参数，可在竖线后加监视项。暂停时可单步、越过或继续。Ctrl+Shift+F10 取样具名控件。",
    "inspection": "Ctrl+Shift+I 打开控件检查与追踪。配置候选后 F11 启动、F4 定位拾取控件的源码、F2 回放步骤。注意 F2 在设计树里是重命名。",
}


TOOLS = [
    *SDK_TOOLS,
    tool(
        "studio_control",
        "读取当前控件的 SDK 可写属性、类型和事件。回答控件用法时先查此工具。",
        {},
    ),
    tool(
        "studio_help",
        "查询工作台的操作入口和快捷键。",
        {"topic": {"type": "string", "enum": list(HELP)}},
    ),
]


grant = json.loads(os.environ.get("STUDIO_ASSISTANT_SCOPE", "null"))
if grant:
    from agent_project import Project

    project = Project(**grant)
    if grant.get("diagnose") and not project.scope:
        TOOLS.append(
            tool(
                "studio_diagnose",
                "只读查看 Studio 最近的观测。runtime 为候选检查器控件、布局、绑定和帧，console 为控制台最近输出、暂停栈、异常、变量和运行取样，problems 为当前版本问题，build 为构建预览及回归状态，release 静态检查磁盘发布清单。",
                {
                    "topic": {
                        "type": "string",
                        "enum": ["runtime", "console", "problems", "build", "release"],
                    }
                },
            )
        )
if grant and grant.get("inspect", True):
    TOOLS.append(
        tool(
            "workbench_snapshot",
            "本轮工作台连接、活动文档、未保存标志、版本、UTF-8 字节选区、设计控件和属性来源。断开时仅磁盘。",
            {},
        )
    )
    views = ["diff", "files", "lines", "search", "components", "nodes", "styles"]
    if not project.scope:
        views.append("scripts")
    TOOLS.append(
        tool(
            "project_query",
            "按授权查询本轮源码，优先工作台编辑版本。diff 比较指定文件编辑版和磁盘版。files 列文件，lines 读行，search 查原文含资源、绑定及调用，components 查导入与组件定义引用，nodes 查布局、父子、属性表达式与事件，styles 查命名样式。项目另有 scripts 查模型、动作和服务候选。file 为清单相对路径或空串查全部，query 为子串或空串，start 从 1 或 next 续查。返回位置、版本与跳过文件。",
            {
                "view": {"type": "string", "enum": views},
                "file": STRING,
                "query": STRING,
                "start": {"type": "integer"},
            },
        )
    )


def call(name, args, catalog):
    if name == "studio_diagnose":
        return project.diagnose(**args)
    if name == "workbench_snapshot":
        return project.snapshot
    if name == "project_query":
        return project.query(**args)
    if name == "studio_control":
        return catalog or "当前没有可用的 SDK 控件目录。不要推测属性和事件。"
    if name == "studio_help":
        return HELP[args["topic"]]
    db = Path(os.environ["STUDIO_BUILD"]) / "studio-knowledge.sqlite"
    with sqlite3.connect(db.as_uri() + "?mode=ro", uri=True) as conn:
        return lookup(conn, name, args)


if __name__ == "__main__":
    catalog = json.loads(os.environ.get("STUDIO_ASSISTANT_CONTEXT", "{}")).get(
        "catalog"
    )
    print(json.dumps(TOOLS), flush=True)
    for line in sys.stdin.buffer:
        request = json.loads(line)
        name = request["tool"]
        try:
            if name in ("workbench_snapshot", "project_query", "studio_diagnose"):
                project = Project(**grant)
            value = call(name, request["args"], catalog)
            text = (
                value
                if isinstance(value, str)
                else json.dumps(value, ensure_ascii=False)
            )
            print(json.dumps(dict(text=text)), flush=True)
        except (sqlite3.Error, OSError, ValueError, OverflowError) as err:
            print(
                json.dumps(
                    dict(error=True, text="无法读取所请求的资料：" + type(err).__name__)
                ),
                flush=True,
            )
