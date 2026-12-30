# M56–M60 Windows 验收

日期：2026-12-30。Studio 基线 `d95d2ca`，同批 libsimple 基线 `bd0a625f`、simple-music 基线 `8c6cb12`，
验收对象为上述基线上的本批 M56–M60 变更。本次开发和新增验收平台为 Windows x64、MSVC 19.52、Release、NativeGui/Vulkan。

## 实现与逐项结果

| 项目                | 实际结果                                                                                                                         |
| ------------------- | -------------------------------------------------------------------------------------------------------------------------------- |
| 56.1 组件库         | 组件、参数、默认值、插槽、事件、引用、按需缩略图和合法导入通过；插入与导入作为一次草稿事务撤销                                   |
| 56.2 设计系统       | 复用状态预演、样式定义与引用、提取样式和场景对照；令牌来源、未引用标记及标量编辑接入当前主题文件；间距令牌改动不提前写盘         |
| 56.3 跨页共享       | 影响清单包含两个调用页面；共享定义修改、撤销/重做、保存重载后两页全部标签更新，实例覆盖和资源绑定保留                            |
| 57.1 模板定义       | 从实际重复行双击定位精确声明；运行实例与绑定结果仍只读，修改定义后全部行重载更新                                                 |
| 57.2 设计数据       | empty/single/many/long/missing/loading/error/readonly 八种场景通过，数量为 0/1/50/2/2/2/2/2；画布与场景画板使用同一规则          |
| 57.3 账本与播放列表 | 既有账本页面完成模板定位、保存重载与撤销恢复；播放列表复用产品虚拟行，滚到第 36 行及末段后没有重复累积；未修改业务数据           |
| 58.1 有范围的检查   | 选区范围、版本、本地布局规则与当前画板摘要进入审阅上下文；范围外候选拒绝，截图仅由当前消息显式附带                               |
| 58.2 审阅与审批     | 参考图/原图/候选并排；拒绝、应用草稿、整组撤销/重做、旧保存审批失效、新审阅保存通过；360/760dp 重渲染后事件与绑定保留            |
| 59.1 原生宿主       | 可信注册、模型、模拟服务和 UiHost 包装均在独立进程；首次显式启动、模式重建、会话诊断及崩溃恢复通过                               |
| 59.2 原生应用       | simple-music 设置、音效、播放栏及虚拟列表通过；Footer 运行态修改 FontSize 后播放标签仍为 Pause，撤销恢复源码且模型保持，停止重置 |
| 60.1 两种交付       | 源码联编及独立安装 SDK 均完成空目录 Python/原生工程创建、修改、绑定、检查、调试、构建、打包、独立启动与第二次重启                |
| 60.2 组合操作       | 多文件定义/覆盖/绑定、设计数据、画板、审批、键鼠与原生拼音、缩放、滚动、异常恢复、项目隔离及 Studio 自编辑通过                   |
| 60.3 复跑与边界     | 本记录、使用指南、宿主示例和各仓库记录已更新；源码构建、安装消费与未验证环境分别记录                                             |

M58 的窄场景夹具有意保留固定宽度根容器，因此保存后仍有两项根越界问题，宽场景为零项。
本次确认修正的是标题裁切，并未把根容器的有意约束冒称为全部修复。
远程模型的建议质量没有实测；本地范围、图像接合、渲染和审批合同已验证。

## UI/UX 与输入验收

实际查看了组件详情、缩略图、令牌草稿、中文属性、双页重载、模板源码定位、设计数据配置、
空画板、视觉审阅三列、保存后两尺寸画板、原生运行与恢复以及自编辑后重建的工作台。
检查深浅色可读性、对齐、间距、图标、焦点、滚动裁切、浮层及按钮状态；不只依据截图存在或脚本成功判断视觉通过。

用户反馈的三个工作台问题已处理：默认控件不再使用独立硬编码灰色；默认属性只显示中文名称，
悬停可查源码属性路径；选区路径使用紧凑文本面包屑，停靠短标题按内容测量。
账本的长路径实际出现前置省略入口，当前层级和分隔符可读；浅色短页签与深色工作台均复看。
组件库“样式与状态”打开当前选区属性菜单，实际执行悬停预演后状态栏标记仅显示样式，未产生源码修改。

原生输入法专项使用 Windows 微软拼音，在临时工程的源码注释中逐键输入 `ni`，
实际看见光标附近候选窗并用空格提交“你”；另输入 `h` 后 Escape 取消，未写入未提交拼音。
Ctrl+Z 撤销中文提交及注释后恢复原稿，未保存到业务文件。直接注入 Unicode 不作为此项输入法证据。

M59 的 32 个主题、语言、窗口组合由未参与实现的独立验收者逐幅检查，
结论及列表菜单 R01/R02 的发现、修订和关闭依据由 simple-music 的 `docs/studio-native-host-ui-review.md` 记录。
正式播放器另外在隔离空数据、静默模式、仅系统 PATH 下启动并正常退出；没有连接账号、业务网络或输出音乐。

## 构建、安装与失败修正

- 源码联编 CTest：21/21 通过。
- 独立安装 SDK 构建 Studio：14/14 CTest 通过。
- 源码与安装版工具各生成 Python blank、native dashboard，共四套应用包；每套独立启动与重启均通过，Python 包包含实际计数按钮回归。
- Studio 自编辑使用完整一次性源码副本：在编辑器改变 Workbench 配色，整次撤销/重做、保存、安装 SDK 独立重建、启动新版并查看新配色预览通过；原仓库 UI 源码未变。
- libsimple 当前公开头经 Clang-cl 和 MSVC 检查通过；本批工具闭包、脚本插件、运行库和头使用同一候选。

首次安装应用启动失败来自 SDK 中旧 app_host 与新库组合，重建完整工具闭包、重新安装与打包后通过。
后续安装消费 CTest 发现仅源码分支查找 Python 开发环境，导致安装分支没有暂存标准库；
修订为存在 Python 插件时统一查找并沿既有 StagePython 暂存，取消错误的外部 PYTHONHOME 后 14/14 通过。
源码包最初的回归驱动缺少 win32api，换用已打包且包含 pywin32 的匹配驱动后通过；失败目录和日志保留。

模板双击回归曾因前台焦点和消息次序失败；实现改为按当前版本排队定位，测试明确激活与完成首击，
不靠删除断言放宽要求。属性撤销比较同时修正 Windows CRLF 与编辑器 LF 的区别，磁盘字节独立核对。

## 复跑入口

在仓库根目录、已初始化的 Developer PowerShell 中使用当前同批 SDK、DLL 和 Python 模块。
`$env:STUDIO_PYTHON` 为匹配插件的 Python 3.14 x64，交互回归驱动需安装 Pillow、pywin32 及自动化客户端。
以下输出均为忽略目录；GUI 测试按顺序运行，不共享同名 endpoint。

```powershell
ctest --test-dir build-m6 -C Release --output-on-failure
ctest --test-dir build-windows-embed/installed-build -C Release --output-on-failure
& $env:STUDIO_PYTHON -B tests/m56_library_windows.py build-m6 build-windows-embed/m56-review --light
& $env:STUDIO_PYTHON -B tests/m57_templates_windows.py build-m6 build-windows-embed/m57-review
& $env:STUDIO_PYTHON -B tests/m57_templates_windows.py build-m6 build-windows-embed/m57-ledger-review --ledger --light
& $env:STUDIO_PYTHON -B tests/m58_visual_windows.py build-m6 build-windows-embed/m58-review --light
& $env:STUDIO_PYTHON -B tests/m59_native_windows.py build-m6 "$env:MUSIC_BUILD/music-studio-preview.exe" "$env:MUSIC_ROOT" build-windows-embed/m59-review --page Footer
& $env:STUDIO_PYTHON -B tests/m60_delivery_windows.py tools build-m6 build-windows-embed/m60-source-review
& $env:STUDIO_PYTHON -B tests/m60_delivery_windows.py tools build-m6 build-windows-embed/m60-source-review --deploy
```

安装消费把工具目录和构建目录换成安装包 `bin/tools`、`bin`，并传入
`--sdk "$env:SDK_PREFIX/lib/cmake/libsimple"`。构建配置仍需提供项目现有依赖前缀、OpenSSL、JSON、Python 和运行库目录。
便携 Studio 使用现有 `tools/portable.py` 组装，不把裸 CMake install 当作包含 Python CLI 与模块的开发分发包。

Studio 自编辑复跑：

```powershell
& $env:STUDIO_PYTHON -B tests/m60_self_host_windows.py "$env:STUDIO_BIN" "$env:SDK_PREFIX/lib/cmake/libsimple" build-windows-embed/m60-self-review @studioCmakeOptions
```

`studioCmakeOptions` 使用与安装消费构建相同的依赖参数。
本次最终产物分别保存在 `m56-final-review`、`m57-ledger-final`、`m57-debug2`、`m58-multiscene-final2`、
`m59-property-final5`、`m59-menu-final-light`、`m60-source-final`、`m60-installed-final`、`m60-self-final` 等构建子目录，
需要复跑生成，不是随文档交付的附件。

干净系统、物理多 DPI、真实音频、账号、远程模型建议质量以及其他平台未在本轮验收。
历史 Linux 结果仍保留原有平台标注，本次 Windows 结果不替代它们。
