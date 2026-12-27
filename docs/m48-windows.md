# M48 实时联调与混合开发

Windows 11 x64，144 DPI，MSVC Release 源码联编。基线为 Studio aad8044 加本阶段改动、libsimple 448ec4a6。验收对象为新建的 Python、Lua 账本和混合仪表盘。请使用可信项目与隔离数据目录。脚本和插件使用当前用户权限，生成调用前需要显式启动联调。

## 项目中心

1. 按 Ctrl+Alt+P 打开项目中心。新建 Python 账本，预览并应用「拆分结余」，再添加原生模块。可以在应用后整体撤销最近一次变更。点击「脚本联调」，分别查看宿主进程、C++ 构建编号、改动文件、保存和生效版本、更新时间和构建耗时。只有已保存的文件进入快照。原生源码修改需点击「重启联调」重新构建。
2. 打开新增窗口，在草稿中输入 `Lunch,-28`。修改 `Notice.gui` 里的共用状态行和取消按钮，核对原窗口、编辑焦点和隐藏确认窗重开后的样式。删除确认期间主窗输入被阻止，多次保存等关闭后一起应用。任务栏显示业务动作、对话框、组合输入或应用发布的任务，以及当前窗口草稿字节数。另存草稿会写出明文，按界面提示自行取回。Lua 账本仅保留当前会话的记录。
3. 修改 `rules.py`、拆分后的 `balance.py` 或 `rules.lua`。宿主按 `script.live.rules` 和 `modules` 的顺序传递同一快照中各文件的源码。账本核对记录、编辑主键、统计值、异步函数和参数形状后切换，保留原连接。约定规则和模块为同目录、无外部写入的独立代码。动态导入、入口、清单或窗口结构变更需重启。恢复上次版本时停止自动同步，显式重启后再载入项目。外部业务副作用不能通过快照撤销。
4. 点击「浏览服务」看运行版的工厂、方法、参数和结果。输入 `counter.math balance [3200, -78]`，按 Enter 或「生成调用」。Python 片段放在异步动作内，Lua 片段放在有 self 的模型方法内。输出区可选择复制，生成时不会调用业务方法或写入源码。点「日志」回到运行输出。生成器覆盖本批服务的 int64 和数组，按实际描述拒绝未知方法、越界整数、布尔值及错误元素。Lua 空表没有明确数组类型。其他签名可浏览，使用运行时 API 编写调用。
5. 新建混合仪表盘，启动联调。C++ 每批生成 32 个软件样本，计算相邻均值，经 `libsimple.chart.model` 提供 `counter.signal` 的拥有型快照。窗口 `charts` 映射命名的 CartesianChart。脚本只接收峰值、总和和数量。点 Pause 后修改 `analysis.lua` 的 limit 可在同一帧重算告警。修改页面会重接图表，入口改动需重启。采集定时为 120 ms，属于有界批量示例，未测持续高吞吐或硬件数据源。

## 复跑

按 [M39](m39-windows.md) 配置开发环境。以下使用带 pywin32 和 Pillow 的驱动，宿主使用 CPython 3.14。调试回归另外使用 [M47](m47-windows.md) 中的 Lua 工具配置。

```powershell
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
$env:Path = "$env:STUDIO_BUILD;$env:STUDIO_PYTHON_HOME;$env:Path"
$python = Join-Path $env:STUDIO_PYTHON_HOME python.exe
cmake --build build-m6 --target studio-script-examples -j 4
ctest --test-dir build-m6 -R '^studio_(project_tools|offscreen_books_python|model_lua|model_python|trace_panels)$' --output-on-failure
python -B tests/isolated_win32.py tests/service_win32.py build-m6
python -B tests/isolated_win32.py tests/live_windows_win32.py build-m6 $python
python -B tests/isolated_win32.py tests/mixed_win32.py build-m6 $python
python -B tests/isolated_win32.py tests/debug_workbench_win32.py build-m6/simple-studio.exe build-m6/m48/debug
```

## Windows 实测与界面复核

- 复用 NativeGui 的窗口归属、模态输入、控件身份、脚本通知、脚本工厂注册表、插件扩展和图表模型。宿主原来只读单个桌面规则文件，使用约定状态等待确认，未向开发工具报告方法签名，也没有窗口到快照提供者的映射。本次补齐宿主清单和诊断，Studio 处理文档事务、候选构建、展示与示例。删除了旧的 `script.live.defer`，确认窗改用 `owner` 和 `modal`。
- 实看 960 × 650 dp 的深浅项目中心，核对按钮文字、输入焦点、标题、文件和耗时列、错误定位、重启选项和输出区。输入 280 项数组，检查输入框横滚、Enter、鼠标、长调用换行与翻页至末尾。观测字符串只报告前 512 字节，完整输出另看实窗。初版共享按钮过窄，使原取消坐标误触删除，改成两列等宽网格。复验两种账本同一点击位置均取消，确认期间不再展示隐藏编辑框的旧草稿。页面更换后未重点击即可继续输入和退格。
- 临时账本中，共享组件绑定错误不替换旧页，恢复后验证更严格的金额上限拒绝保存。删除确认挂起 v6、v7，取消后直接应用 v7。替换错误的同步结余函数时保留 v7，改回异步函数并临时加 10 后 v9 的核对结果为 3,090。还原结余函数后，v10 更新成功。重启同一工程，在新进程点击核对得到 3 笔、3,080。数据库触发器只记录主键 3 的一次新增和一次修改，没有删除或重复写入。Lua 会话记录核对为 3080。
- 在 C++ 核算延迟期间连续保存两版并核对调用计数，只有一次执行。注入编译错误，定位源码、修复、取消重启、另存草稿再重启。故意请求缺失服务，旧动作结束后启动失败，再恢复上次已呈现快照。确认恢复期间没有重放核算，手动核算得到 3,124。脚本和页面更新不改动模块及其构建日志。
- 仪器停在同一帧，阈值由 110 改成 90、85，告警由 Normal 变 High。拒绝返回错误类型的规则和丢失了图表目标的页面。修复后波形区像素与暂停时相同，恢复采集并连续保存至阈值 108，帧号增加且曲线变化。实看坐标、图例、状态与底部说明。取消重启保留窗口，确认重启后换进程加载最后的规则。
- 运行生成的 Python 和 Lua 调用均得到 42，另验 Lua 计数器、仪表盘和整数溢出。并行首跑中 Python 首次异步调用因导入 asyncio 超过 2 秒而失败。改在注册异步动作时导入，复跑检查模块已加载且调用通过。冷启动仍有导入成本，测试分开等待构建结束和首帧。五项相关 CTest 和 M47 账本调试回归通过。
- 测试通过隔离桌面的窗口消息和 PrintWindow 实看。日志与截图复跑生成在 `build-m6/m48`、`build-m6/mixed-test` 等忽略目录。未覆盖物理鼠标跨屏、输入法候选、独立安装环境、其他系统及硬件。沿用路线图暂缓项。
