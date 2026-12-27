# M42 混合文档与停靠式调试实测

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

基线为 Studio d4b01e3 加本次改动，libsimple d37b4360 工作区。Windows 11 x64、144 DPI、MSVC Release。沿用 SourceFile、TextArea、ImageView、DockWorkspace、CommandPalette、TaskScope 和 SubProcess。复用现有脚本着色、动作调试器和工程构建，两个构建入口共享编译位置解析。未修改框架和第三方文件。

## 操作

- Ctrl+P 搜索当前 GUI 导入图、项目内 Python、Lua、C/C++、JSON、XML、PO、文本和图片等文件。最近 20 项优先，工作区保存顺序。文件发现跳过隐藏、构建和包目录，深度上限 12，候选上限 4096。图片只读，SVG 按文本打开。非 GUI 文件不参与画布和预览的 GUI 解析。
- 文档可按标签拖动或通过命令面板向右、向下拆分和移回主组。Ctrl+Alt+W 关闭其他未修改标签，Ctrl+Alt+X 关闭同组右侧未修改标签，Ctrl+Shift+W 关闭全部未修改标签。固定项和草稿保留。工作区恢复文档、最近记录、布局、选区、滚动和控件树折叠。
- Ctrl+Alt+V 对照编辑器与磁盘的同一行，显示前 512 处差异，Enter 定位。Ctrl+Alt+U 重新读取干净文档。存在修改时保留草稿，放弃需要单独确认。保存时依然核对外部写入。该视图不合并分支，插入多行会使后面的行产生偏移。
- Ctrl+Alt+O 打开可停靠的构建、输出与动作调试面板。检查与构建读取已保存的工程，编译错误定位到项目中的原生源文件。问题按钮按项目诊断导航。调试输入同步 Python 动作名、可选断点行和 JSON 参数数组。单步、继续、停止沿用独立动作进程。异常返回同一工作台，重开仅还原面板，不重启动作。
- GUI 事件面板的“转到方法”打开工作台的脚本标签。脚本和 C++ 标签共用本地符号大纲、跳转和补全。高级源码工具、发布配置和完整应用联调仍保留独立入口，独立脚本编辑器的外部语言服务尚未迁入。图像格式由框架解码能力决定。

## 复跑与观察

在已配置的 MSVC x64 开发环境和已解锁的交互桌面运行。实窗套件使用测试副本，运行结果放在本地构建目录。

```powershell
cmake --build build-m6 --target simple-studio studio-script-editor studio-project-tests studio-design-tests
ctest --test-dir build-m6 --output-on-failure
$exe = "build-m6/simple-studio.exe"
$hostExe = "build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe"
python -B tests/documents_win32.py $exe build-m6/f42-documents
python -B tests/console_win32.py $exe build-m6/f42-console
python -B tests/commands_win32.py $exe
python -B tests/project_resources_win32.py $exe build-m6/simple-i18n.exe
python -B tests/project_events_win32.py $exe $hostExe
python -B tests/project_components_win32.py $exe $hostExe
python -B tests/recovery_win32.py $exe
```

- CTest 12/12。深浅主题实窗用例分别打开八个标签，核对重复激活、撤销重做、逐字节保存、磁盘修改冲突、批量关闭、拆分合并和恢复。实看编辑区等宽着色、行号、脚本大纲、选中标签、图像等比显示、差异弹层和恢复后的画布。窄分组保留横向滚动，属性区在非页面上提示选择 GUI。
- 真实混合账本临时副本使用可重复的内存账本作为 Python 调试入口。注入 C++ 编译错误，首次打开标签曾丢失行选区，改在挂载后定位。实测第 1 行选中完整错误文本，在工作台内删除、保存，逐字节恢复后实际编译链接成功。动作 add 在第 36 行暂停，单步到 37 行，继续完成。edit 访问缺失记录后定位到第 45 行。实看按钮居中、焦点、变量输出、异常文本、同页高亮和重开后布局。没有启动持久化账本业务流程。
- 复跑命令、翻译资源、真实 Lua 绑定事件、组件提取和恢复。恢复用例曾在撤销后画布尚未重新布局时点击重做，改为等待根节点实测尺寸，重跑后恢复与外部冲突通过。
- 本轮未覆盖全部工具面板停靠、鼠标跨组拖放、源码折叠、所有图标格式和应用与工作台之间的前台焦点切换。只验证 Windows 当前桌面。

## 打包复验

Studio 17dc632 在 Windows 11、150% 桌面按 [S30](s30-windows.md) 复跑。安装版首轮 F10 触发了带 Ctrl 的命令，原样重跑完整安装验收通过。搬移后的 Lua 工程新建、修改、预览、运行与重开通过。首次交付检查拒绝了与当前构建不匹配的 SDK 可视化 DLL，从同一构建树重新安装 SDK 后 8 个归档校验通过。复用 M24 的五个样例包，在本机隔离目录运行 clean_windows.ps1 -Interaction，每包启动两次，十次交互均通过。这次复验早于主窗口圆角改动。全新 Windows、其他物理缩放和远端执行仍待单独验收。

## M42 跨组拖放补测

Studio 31fefa5、libsimple 750773c6 工作区。在独立 Windows 桌面运行以下命令，消息驱动真实窗口，截图由 PrintWindow 生成。深浅主题分别在同一工作台打开 GUI 和 Python，先用命令向右拆分，再按住脚本标签拖至左组的末尾落点。查看目标组蓝色落点、标签栏与代码行号，释放后两文档合并。检查保存文件只有两个标签在主文档组，活动项为脚本。恢复后脚本仍为活动标签，点击 GUI 标签成功。独立桌面的混合文档用例也通过。此次补测不涉及原生浮窗和跨应用前台焦点。

```powershell
python -B tests/isolated_win32.py tests/dock_documents_win32.py build-m6/simple-studio.exe build-m6/m42drag
python -B tests/isolated_win32.py tests/documents_win32.py build-m6/simple-studio.exe build-m6/m43docs
```

## 十种文档与状态栏

Studio `e1d0e0c` 加本次改动，联编 libsimple `6aae3188` 工作区，Windows 11 x64、144 DPI、MSVC Release。使用现有文档会话、TextBlock、ImageView 和图像服务。图片文件不参与保存。ICO 支持内嵌 PNG 或带掩码的 32 位 BI_RGB，选面积最大的一页。SVG 以文本编辑。

```powershell
cmake --build build-m6 --target simple-studio
ctest --test-dir build-m6 --output-on-failure
python -B tests/isolated_win32.py tests/documents_win32.py build-m6/simple-studio.exe build-m6/p1/doc-status
python -B tests/isolated_win32.py tests/dock_documents_win32.py build-m6/simple-studio.exe build-m6/p1/dock-docs
```

- 首次看图发现左下角始终写着 GUI，图片也显示行列与编码。状态栏改为跟随活动标签，图片隐藏光标信息并显示只读。切回 Python 后恢复行列和编码。实看深浅主题下的选中标签、文件列表、行号、脚本大纲、状态栏图标与文字、差异弹层、拆分视图和设计画布。ICO 居中呈方形，PNG 等比留白，采样颜色与输入相符。
- 每种主题打开 GUI、Python、Lua、C++、项目配置 app.json、启动装配 XML、PO、SVG、ICO、PNG 十个标签。七种非 GUI 文本逐一输入、撤销、重做和保存，恢复原文并逐字节核对。GUI 编辑和保存见[空白页搭建](m43-windows.md)。复核重复打开、批量关闭、磁盘冲突保留草稿、拆分合并及工作区重开。已验证的图标范围限上述 ICO 与 SVG，未验收系统图标资源容器。
- 本轮 Studio CTest 12/12。消息驱动独立桌面的窗口，未覆盖切换其他应用的物理前台焦点。

## 混合工程实窗与前台切换复验（42.3、42.4）

Studio 8b8033d 加本次变更，libsimple 0f5554e3 工作区。Windows 11 x64、144 DPI、MSVC Release。使用已解锁的交互桌面，在 x64 开发环境设置 `STUDIO_PYTHON_HOME` 指向与应用宿主匹配的 Python，测试驱动需要 pywin32 和 Pillow。项目、账本数据和最近项目记录从创建前就放在临时目录。复跑生成的日志和截图仅留在构建树。

```powershell
cmake --build build-m6 --target simple-studio simple-app-host
ctest --test-dir build-m6 --output-on-failure
$exe = "build-m6/simple-studio.exe"
python -B tests/console_win32.py $exe build-m6/m42check
foreach ($case in "documents", "dock_documents", "project_structure") {
    python -B tests/isolated_win32.py "tests/${case}_win32.py" $exe "build-m6/m42check/$case"
}
python -B tests/isolated_win32.py tests/commands_win32.py $exe
```

- 用生成的混合账本原始入口，在拆分视图把 Grid 间距从 14 增至 15 dp，保存后逐字节核对。预先从快速打开进入 C++ 文件，再切回 GUI 构建。首次实测发现 Windows 文件枚举与构建工具提供的分隔符不同，同一文件出现两个标签。诊断入口改用库的 Path 统一路径，复验只保留原来两个标签，选中第一行错误，删除保存后与原文件逐字节相同，重新编译链接成功。
- 通过项目运行命令启动同一工程的独立应用。用真实鼠标点击标题栏并核对前台窗口，账本核对两笔记录、结余 3,122。工作台、应用、工作台往返后，C++ 标签和输出未丢失。工作台内 add 停在 books.py 第 140 行，单步到 142 行并继续完成。向 reload_rules 传入无效规则，定位第 98 行的 SyntaxError。动作调试用独立进程，未在运行中的应用进程附加调试器。
- 重开对比三个文档的视图数据及停靠布局，Python 异常行选区与非零滚动位置一致。核对最近工程、最近文件顺序、固定项保留、三种批量关闭、草稿确认、外部变化保留与重载、差异定位、跨组拖入和合并。折叠恢复按当前 GUI 控件树逐文档验证。源码折叠属于第二批语言编辑范围，此次没有实现或验证。
- 实看交互桌面浅色账本、设计页、编译高亮、动作输入、输出和重开位置。错误行、当前标签和状态栏可辨，应用切换后命令可输入。深浅主题独立桌面复查差异层、拖放指示、控件树折叠焦点和恢复。窄编辑区长行需要横滚。一次树用例在首帧前点击未进入设计，增加与其他实窗用例一致的首帧等待后通过。Studio CTest 12/12。没有把独立桌面结果计作前台切换。

## 工具停靠、检查器和测试入口（42.1）

Studio d66323d 加本次变更，libsimple 0f5554e3 工作区。Windows 11 x64、144 DPI、MSVC Release。复用 DockWorkspace 与 Container::move_child，整体移动独立的 UI 组件，保留控件对象、选区和接线。既有声明树中的局部节点不能单独移出。

| 操作 | 入口与边界 |
| --- | --- |
| 项目、资源、文档 | Ctrl+Alt+P 项目中心，Ctrl+R 资源与译文，Ctrl+P 快速打开。项目中心、文件和大纲可拖动。资源查询与命令选择是临时弹层。 |
| 设计 | 在 GUI 文档按 Ctrl+Alt+G，把工具箱和控件树作为一组停靠。再次执行或关闭面板归还画布。全画布时工具随画布显示，切到代码时结束设计。F9 显示可停靠的属性与绑定。 |
| 构建与问题 | Ctrl+Alt+O 打开检查、构建、输出、动作调试和问题按钮，F8 导航问题。构建诊断与运行时定位复用项目文档。 |
| 检查与回归 | Ctrl+Shift+I 打开控件检查与追踪。配置构建候选后 F11 调试、F2 回归、Ctrl+F2 测试结果、Ctrl+Alt+Y 停靠或归还结果。停靠页的检查器可以拾取，F4 定位源码。 |
| 独立窗口 | 实际应用单独运行。显式指定外部应用或独立检查器仍单独开窗。创建、打开另一工程会启动该工程的工作台。系统文件选择器未改动。 |

在上节环境中使用构建树生成的候选配置，独立桌面消息驱动实窗，PrintWindow 检视。示例用例串行占用同一候选端点。播放器仅使用已有的静默测试配置和临时数据目录。

```powershell
$exe = "build-m6/simple-studio.exe"
$profile = "build-m6/studio-source-target-Release.studio.json"
$out = "build-m6/m42check"
python -B tests/isolated_win32.py tests/dock_tools_win32.py $exe "$out/tools" $profile
python -B tests/isolated_win32.py tests/project_run_win32.py $exe $profile
python -B tests/isolated_win32.py tests/project_results_win32.py $exe $profile "$out/results"
python -B tests/isolated_win32.py tests/project_navigation_win32.py $exe
python -B tests/isolated_win32.py tests/project_workspace_win32.py $exe $profile
python -B tests/isolated_win32.py tests/project_resources_win32.py $exe build-m6/simple-i18n.exe
python -B tests/isolated_win32.py tests/project_music_win32.py $exe $env:STUDIO_MUSIC_TEST_PROFILE build-m6/music42-run
```

- 最初放在文件组内时树被压缩，移到编辑器左侧后曾因外层滚动裁掉按钮。去掉多余滚动层，实看深浅主题的按钮行、选区边缘、树滚动、空白和画布。按下键从 Increment 进入文字，拖工具标签并入文档组，核对停靠指示、实际分组、重开和归还。项目中心和检查器起初右侧操作不可见，调整面板最小尺寸、滚动和按钮间距后复查。窄分组标题和长源码仍可能横向截断，需要拉宽或滚动。
- 实测测试结果在底栏和停靠页切换，核对实际失败节点、八幅差异、修正后一致和条件变化。检查器完成通知和工作台呈现顺序不固定，测试从本次操作开始等待两个结果。修正原导航测试误点标签关闭符号的问题。两个候选同时测试曾遇到端点占用，串行复验。源文件构建、调试、回归、失败跳转、草稿保护、检查停止与显式独立检查器均复跑。测试结果入口需要候选配置。没有验证每一种停靠排列或其他 DPI。
- Studio CTest 12/12。深浅主题重新核对检查器的输入焦点、右侧断开按钮和完整底栏。播放器用例在首次读取之后点击拾取，F4 定位、失败后保留草稿与音量四次运行均通过。自编辑、安装资源对应的翻译定位、控件树、属性键盘、文档与控制台在构建树回归。上述停靠变更尚未在其他平台或原生浮窗验收。
