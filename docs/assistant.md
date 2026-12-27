# Studio 助手与本地 Agent

## 打开并继续对话

控件树右键选择「询问 Studio 助手」，或从「视图」菜单、命令面板、Ctrl+Alt+H 进入。当前文档是 GUI 页面时，打开该页面最近使用的会话。右键控件还带入本次工作台选区和可编辑的预填问题。其他文档和未选中文档时进入「整个项目」。打开窗口不会访问模型供应商。

Windows 开发包还可从终端独立启动。将 KIT 指向开发包的 bin 目录，PROJECT 指向项目根目录。省略 `--page` 打开项目会话。

```powershell
& "$env:KIT/python.exe" -X utf8 -B "$env:KIT/tools/studio_project.py" assistant "$env:PROJECT" --page Main.gui
```

同一项目再次调用会通知运行中的 Agent 更新选区和活动会话。Windows 使用本机 Edge 的独立应用窗口。关闭 Studio，仍可继续对话。关闭应用窗口会结束 Agent 和尚未完成的本地请求。没有找到 Edge 时尝试用默认浏览器，页面停止访问约三分钟后服务退出。

左栏按相对路径区分 GUI 文件。点「整个项目」切换到项目对话，点文件名继续对应页面的对话。每个范围可新建多个会话，点击标题重用旧会话。顶部铅笔重命名，垃圾桶经确认后删除本机会话，不操作工程文件。输入 Enter 发送，Shift + Enter 换行。草稿仅在当前窗口保留。等待时可以停止请求，也可切换会话，完成的回答仍写回原会话。

## 关联内容与隐私

| 会话范围 | 默认提供的信息 | 本轮可选附件 |
| --- | --- | --- |
| GUI 文件 | 相对文件名、组件、导入、控件类型与名称。由控件树进入时另有选区属性名和事件名 | 勾选「附带已保存源码」只发送该页完整文本 |
| 整个项目 | GUI 文件清单、工程类型、入口、配置、窗口关系和脚本入口等摘要 | 「附带页面」可多选本项目的 GUI 文件 |

点击输入区左下的目标查看结构摘要和将附带的文件名。可问「这个按钮在页面的哪一层？」或在项目模式勾选两页后问「两个窗口如何复用同一组件？」。解析与附件均取发送时的磁盘版本。工作台传入的控件选区可能含未保存改动，正文需先保存。GUI 文件清单沿用工程工具的扫描规则，忽略隐藏和 build 前缀目录。文件增删后可点左栏刷新。页面移除后仍能查看历史。同一路径恢复文件会继续关联原会话。

每次请求发送当前范围的摘要、本轮勾选的源码、用户问题和该会话最近四轮完整问答。上下文摘要与附件合计上限 256 KiB。成功后清空附件选择，失败或停止时保留问题供修正。停止不能撤回已发出的内容。模型可能在回答中引用附件。避免发送敏感文件或密钥。

历史按规范化项目根目录分库，位于 `$XDG_STATE_HOME/simple-studio/agent/<项目标识>/history.sqlite`。未配置时使用用户目录下的 `.local/state` 作为状态根目录。数据库以明文保存标题、关联路径、成功的问答、工具名称和附件标记，不单独保存附件正文或 API 密钥。工程移动或改名后使用新的位置标识，未实现跨目录迁移。会话删除只作用于本机，不会请求供应商删除数据。

## 配置供应商

在启动 Studio 或独立 Agent 的环境内配置。修改后先关闭对应的 Agent 窗口，再从新环境启动。复用已运行进程时保留其原有配置。

| 变量 | 约定 |
| --- | --- |
| `OPENAI_BASE_URL` | 默认 OpenAI v1 基址。自定义地址包含版本路径，如 `https://<供应商主机>/v1`，也接受以 `/responses` 结尾的完整地址。非回环服务要求 HTTPS |
| `OPENAI_MODEL` | 默认 `gpt-4.1-mini`。使用供应商实际提供的支持 Responses 函数调用的模型 |
| `OPENAI_API_KEY` | 使用 Bearer 请求头发送。回环测试服务可省略。使用自定义地址时请同时换成该供应商的密钥 |

只支持非流式 OpenAI Responses，请求设置 `store=false`。每轮最多四次 HTTP 请求，连接和读取超时为 45 秒。使用系统指令限制助手回答 Studio 相关问题，实际回答范围和准确性仍取决于模型。

## 实现与复用

- Studio 继续使用 libsimple 进程接口、工作台命令与文档快照。控件属性类型和事件来自 `describe_ui_control`，页面结构复用 `studio-author` 的正式解析。Agent 复用工程工具的文件枚举、路径边界和用户状态目录。
- `tools/studio_agent.py` 由独立 Python 进程承载。它管理本地 SQLite、会话关联、请求进程和 Web 窗口。仅监听 IPv4 回环地址，通过不同的随机凭据区分工作台唤起和页面操作。浏览器不直接持有供应商密钥。Markdown 由本地 markdown-it-py 渲染，关闭原始 HTML、外部图片和链接。代码块支持复制。
- 当前 SDK 的可选 C++ Agent provider 提供 Chat Completions 与 SSE。这里沿用既有 Python Responses 客户端，使用 Python 标准库提供本地 HTTP 服务与持久化，无需增加原生 SDK 依赖。
- Responses 函数调用通过本地 MCP stdio 转发。`studio_control` 查询本次选区的 SDK 可写属性与事件，`studio_help` 返回工作台操作说明。未知工具或参数被拒绝。未开放任意文件访问、执行命令、修改工程或自定义远程 MCP 服务。

## Windows 验收与复跑

基线为 Studio `e4a0b13` 加本次助手变更、libsimple `9d67b90f`。打包按 [M8](m8-windows.md) 准备 Python 模块，包含 markdown-it-py 及其依赖。源码联编从构建目录的 modules 或解释器环境加载。界面回归使用本机 Edge，测试驱动 Python 另装 Playwright。每次运行指定新的输出目录。

```powershell
ctest --test-dir build-m6 --output-on-failure
& "$env:KIT/python.exe" -B tests/isolated_win32.py tests/assistant_win32.py $env:KIT build-m6/agent/replay-window
python -B tests/agent_web.py $env:KIT build-m6/agent/replay-web
```

Windows x64、150% 桌面缩放。隔离桌面实窗检查右键目标、快捷键重复唤起、窗口与进程复用、工作台关闭后继续运行、关闭助手后退出。Web 自动化覆盖深浅主题、窄窗口侧栏、中文提问、代码块和表格、长回答、预览、附件、同名页面与项目隔离、重启恢复、后台完成、删除页面后保留历史。初测选择附件后立即发送时可能先于对话框关闭事件，改在表单确认时同步保存选择，复测两页内容均到达本机服务。另测未开放工具、HTTP 401、停止慢请求及错误恢复。只使用测试密钥和回环模拟服务，未测真实供应商、物理键鼠、非 Edge 浏览器或其他平台。
