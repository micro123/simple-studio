# M49 Windows 工程与发布

基线为 Studio `95bcefc` 加本阶段变更，libsimple `9d67b90f`。Windows x64、MSVC、Ninja、150% DPI。只使用同批 SDK 和安装目录内的宿主、解释器、脚本插件、资产工具与自动化客户端。生成工作台和 SDK 使用源码，创建工程之后编译应用只用安装 SDK。开发机还需外部 CMake、Ninja、MSVC 开发环境，未验收 S29 和 S30。

## 从项目中心操作

用 Ctrl+Alt+P 打开项目中心。填空目录、选择语言及模板、预览新项目、核对差异后应用。工具、多窗、主从提供 Python 与 Lua 版，分别统计 Unicode 字符、在从窗修改共享任务状态、选择设备查看详情。分析选择混合，Lua 显示 C++ 批次的数量、均值、峰值和峰均差。混合仪表盘显示阈值与告警，混合账本使用 Python、SQLite 与 C++ 结余服务。空白、设置和仪表盘支持四种类型，C++ 入口使用公开的 NativeGui API。账本支持两种脚本和混合。无效组合给出提示。

- 在「工程管理」加入当前工程，再打开另一目录并加入。下一项目循环切换，或在命令框输入 `use 2` 并点预览。列表按用户状态目录保存，移出不会删除源码。切换停止当前联调，工作区只对当前工程执行操作。
- 「文件与依赖」展示页面、模块、SDK、构建参数、资源映射和其他文件。对项目内已有文件执行 `include images/logo.png`、`exclude Notes.gui`。页面同步进入设计清单。排除不删除原件，拒绝入口、模块与规则，支持差异预览、应用、整体撤销和版本冲突检查。原生模块通过「添加原生模块」接入，当前模板支持一个 counter.math 模块。无需编译的资源可先用系统工具复制到项目中。
- 选择 Debug 或 Release、源码联编或安装 SDK。也可用 `select sdk 目录`、`select toolchain 文件` 指定 CMake 配置目录和工具链，`select toolchain default` 恢复环境默认值。切换工具链重新配置缓存。多窗工程的设计页不改变运行和发布主入口。
- 「发布配置」展示并检查当前应用。输入 `release version 1.0.7`、`release target windows-x64`、`release plan tests/scope.semantic.json` 后分别预览和应用。仅打包 Windows x64 Release。支持 output、python、packages 和分号分隔的 runtime、imports。检查资源、后端、服务、SDK、解释器和计划。打包时进一步核查 PE 架构、DLL、相对导入、Python 依赖与冲突。
- 数据策略 shared 在同次回归两轮共享目录，fresh 每轮独立。日志 full 保留启动日志，summary 在该轮成功后删除启动日志，保留步骤、状态和任务日志。设置写入下次打包的清单。部署验证 ZIP 内容后启动一次，回归使用最近成功包运行两次。失败可查看状态和日志，取消打包不替换最近成功包。
- 以 `.semantic.json` 结尾的计划是步骤数组。例 `[{"op":"set","id":"Source","value":"Demo"},{"op":"wait","id":"Result","value":"字符数    4"}]`。id 对应页面控件名，window 默认 0。先等宿主显式启用的端点，再等可见值或可用按钮，invoke 执行动作。通过公开 Client 操作，不按文字坐标猜测。独立 C++ 进程继续使用外部交互计划。仅运行可信项目和计划。

## 复跑与观察

在已有 Release 联编树、同批 SDK 和 [安装开发包](s12-install.md) 基础上运行。将 STUDIO_SDK 指向 SDK 的 lib/cmake/libsimple，KIT 指向安装版 bin。每次使用新的输出目录。工程测试驱动在仓库中，项目中心子进程移除源码构建目录环境变量。运行产物在忽略目录复建。

```powershell
ctest --test-dir build-m6 --output-on-failure
& "$env:KIT/python.exe" -B tests/isolated_win32.py tests/engineering_win32.py $env:KIT build-m6/m49/engineering
& "$env:KIT/python.exe" -B tests/isolated_win32.py tests/installed_templates_win32.py $env:KIT build-m6/m49/templates
python -B tests/isolated_win32.py tests/release_panel_win32.py $env:KIT build-m6/m49/panel
& "$env:KIT/python.exe" -B tests/isolated_win32.py tests/release_errors.py $env:LUA_ARCHIVE
```

安装版实窗自输入混合分析目录至保存约 4.22 秒，另建工具项目、重开、切换、打包与双轮回归总计 18.31 秒，其中打包 5.96 秒、回归 1.93 秒。两轮分别等 Pause、调用 Toggle、等 Start、再次调用、等 Pause。验证长中文文件名、入口排除失败、Debug 阻止发布、撤销、重开、版本、独立数据及日志。另对选中 Edit.gui 的 Python + C++ 账本设置独立工具链，双轮均命中主窗 Summary 并调用 Reconcile。实测六种新增脚本组合，子窗更新后主窗同步。

查看隔离桌面真实窗口的 PrintWindow 画面。初版报告按剩余空间伸展时遮挡底行。限制普通页与管理页报告高度后，鼠标在两页均能点击「应用变更」，Page Down 滚至第二轮末步，底部按钮保持可见。深浅主题路径、按钮、禁用状态与文字可辨。鼠标切换明暗，Tab 焦点边框进入报告，长文本在框内滚动，左右组对齐，未见浮层遮挡。核对文本统计、主从和两个任务窗口。使用窗口消息和语义操作，未测物理输入或其他物理 DPI。

Studio CTest 12 项通过。发布面板 Lua、Python、原生、混合、账本五类样例双轮通过。旧断言仍按柱状图和旧统计行检查，更新为原生曲线区域、阈值及告警后复验。十项故障覆盖传输、版本、破损、启动、交互、错误架构、缺包、规则导入、缺规则和缺页。检查通过不代表外部工具链或动态导入一定可用，最终以实际构建和运行结果为准。
