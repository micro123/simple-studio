# M42 混合文档与停靠式调试实测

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
