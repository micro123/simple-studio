# S30 Windows 持续回归

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

[工作流](../.github/workflows/windows.yml) 在 main 推送时运行普通检查。手动在 main 选择 build 或物理桌面缩放 100、150、200。普通检查和交互检查都使用 [同一入口](../tools/windows_regression.py)。实窗任务先核对主显示器的系统 DPI，档位不匹配时直接失败，不改变显示设置。使用单显示器、已解锁的交互式桌面，每次只运行一套实窗测试。

## 执行器准备

仅限可信主分支的专用 Windows x64 自托管执行器。普通任务标签为 `studio-build`，交互任务标签为 `studio-desktop-100`、`studio-desktop-150` 或 `studio-desktop-200`。交互执行器从用户桌面启动，不作为后台服务运行。构建与运行日志、截图及测试资料保留在本机，分享前须脱敏。下一次检出会清理工作目录。

- 使用 MSVC x64 开发环境，确保 cl 和 link 命中 MSVC。回归进程为新建工程设置 CC 和 CXX 为 cl。安装 PowerShell 7、Ninja、CMake 和命令行 Python，按 [M8](m8-windows.md) 准备 pywin32、Pillow、pefile 和 markdown-it-py。独立设置 STUDIO_PYTHON_HOME 指向脚本插件使用的 CPython 3.14 开发安装，STUDIO_CI_MODULES 指向为它准备的模块目录。执行器还需配置 STUDIO_PYTHON_EMBED 指向 [M8](m8-windows.md) 指定的 Windows x64 嵌入包原始 ZIP。
- STUDIO_CI_CACHE 指向工作目录外的 CMake 初始缓存脚本。通过 CMake 的 set 命令写入 CACHE，指定 STUDIO_LIBSIMPLE_SOURCE_DIR、CMAKE_PREFIX_PATH、STUDIO_RUNTIME_DIRS，按本机依赖布局补充 OPENSSL_ROOT_DIR、ICU_ROOT、nlohmann_json_DIR 和 vcpkg 安装目录与目标三元组。运行库搜索顺序须与 SDK 一致。不要复制其他构建树的 CMakeCache.txt。
- 实窗执行器另设 MUSIC_PROFILE、MUSIC_PREVIEW、LAB_BUILD。使用配套 simple-music 的静音测试候选配置、预览宿主和已构建分析工作台的 libsimple 测试树。页面根取自候选配置中的 SIMPLE_MUSIC_TEST_GUI_ROOT。分析示例及其测试依赖须能在 PATH 中解析。框架和音乐工程均在工作目录外单独准备，记录所用版本。
- 不在同一机器上并行编译和进行实窗计时。实窗任务会启动本地测试程序和文件选择器，使用隔离资料。

## 本机复跑

从仓库根目录使用 [M23](m23-windows.md) 的已配置 Release 构建树和 modules 目录。每次指定新的输出目录。第一条可在无交互会话运行，第二条包含第一条的全部检查。

```powershell
python -B tools/windows_regression.py build-m6 build-m6/check
python -B tools/windows_regression.py build-m6 build-m6/desktop150 --desktop 150
```

普通任务构建并安装同批 SDK 与 Studio，执行 CTest、离屏用例、包摘要与共享 DLL 检查。实窗任务先在独立桌面分项运行 14 组安装版用例。安装版混合文档截图在 documents，开发构建在 documents-dev。实窗任务继续执行安装、搬移、恢复、自编辑、音乐预览与联调、仪器分析、框架测试和五包发布，复跑 [S29 独立验收脚本](m24-windows.md)，再使用同批构建树中的工作台和宿主运行 M16～M22 的多选、拖动、视图、事件、主题、组件与调试专项用例。后续增加的 [M39](m39-windows.md) 和 [M40](m40-windows.md) 用例也在开发构建上运行，需预先关闭同名示例和脚本编辑器，保持桌面空闲。首个失败命令返回非零状态，本地检查终端中的 Running 行定位步骤。执行器在 build-ci 下保留 configure.log 和 regression.log，分别记录配置及回归步骤。CTest 日志位于相应构建树的 Testing/Temporary。实窗截图及日志在输出目录的 installed、self、music、lab、samples 和 isolated 下。ci 目录保存开发包，delivery 目录保存完整交付包。

## 本地验证记录

以 Studio b8f633c 加本次回归入口、libsimple 753ccb9d、simple-music 8a7c3f5 为基线。Windows 11 x64，MSVC Release，单显示器 3840 × 2160、144 DPI。命令行 Python 3.15，随包 CPython 3.14。工作流 YAML 和 PowerShell 脚本在本机解析并分步执行，未向远端推送，也未注册或调度自托管执行器。

- 从空构建目录配置，最初缺少 OpenSSL 路径，补齐执行器初始缓存后编译通过。普通任务通过 11 项 CTest，包含 Lua、Python 计数器及账本三项离屏测试，并核验 Studio 与 SDK。编译仍有已有的 MSVC 异常选项覆盖和 I18n DLL 链接声明警告。
- 首次并行编译另一棵树时，框架 runtime_ui 超过 20 秒。停止并行编译后独立复跑 16.75 秒，串行回归 17.76 秒。保留原超时。Windows PowerShell 5.1 从 pwsh 子进程继承的模块目录导致 Get-FileHash 不可用，恢复其自动模块搜索后五个应用启动和双轮交互通过。
- 实窗初次拖动被旧的测试错误对话框遮挡，窗口宽度没有变化。改用屏幕右侧留出拖动行程，先核对命中窗口。多选测试用真实鼠标点击进入设计视图，保留发送 Ctrl 前的前台窗口断言。分项复测通过。实看两种计数器读数、账本导入后页脚、混合波形、播放器均衡器、分析时频与历史页、工作台重开主题、组件事件面板、调试单步和异常行。
- 以 100 和 200 参数运行时均在构建前检出实际 144 DPI 并退出。该结果仅验证错配拒绝。本轮暂缓 S29 全新系统、S30 的 100% 和 200% 物理桌面复测及远端 CI 实跑。
- 最终在 build-ci 构建树以 final150 为输出目录连续运行完整入口，进程退出码 0。两次 Studio CTest 各 11/11，框架三项目标逐项通过，runtime_ui 17.09 秒。安装、搬移、恢复、四类实际工程及 M16～M22 七项专项用例均通过。独立复核八份 ZIP 摘要与五包十轮交互结果。关闭属性、打开属性和拖动 Dock 分隔条分别记录 69、70、66 帧，帧耗时 P95 分别为 3.431、4.444、4.119 ms。记录为本次构建实测，未设跨设备性能阈值。

## M40 后复跑 M16 至 M24

基线为 Studio 2cf8a8f 加本轮修正、libsimple d37b4360，Windows 11 x64、MSVC Release、3840 × 2160、144 DPI。联编期间框架另有文件选择退出改动。播放器使用 8a7c3f5 工作区的静音测试构建，含并行开发中的播放器改动。仅在隔离资料中测试，未验收播放器的其他改动。本轮分项执行，未调度远端任务。

### 发布与交互

按上面的普通检查、[M23 发布步骤](m23-windows.md)和 [M24 独立交互](m24-windows.md)复跑。Windows 实窗回归入口现用安装包中的解释器执行以下负例，交付目录中应只有一份 Lua 应用包。

```powershell
$lua = Get-Item "$env:DELIVERY/lua-*.zip"
& "$env:STUDIO_BIN/python.exe" -B tests/release_errors.py $lua.FullName
```

- 首次增量安装检出 simple-script 旁的 script.dll 落后于 simple-app-host。框架构建依赖加入实际 DLL，重新链接后两份摘要一致，保留安装时的冲突检查。补齐交付入口遗漏的 studio-toolbox-tests。Studio CTest 12/12 通过。
- 账本规则拆分后，发布工具误将相对导入的 rules 当成外部包。改为从打包暂存区递归检查相对导入，随包解释器验证外部依赖。实测未登记 rules.py、规则模块缺少外部包、配置声明的包缺失均在构建阶段拒绝。连同传输、版本、启动和交互等共十个失败用例按预期归类。
- 项目中心发布五个应用，各两轮交互通过。Windows PowerShell 5.1 独立启动五包，再次核对十轮交互结果。实看项目中心深浅主题、Tab 焦点和打包状态，两个计数器达到 2，混合波形恢复到 32 根柱。账本编辑保存后重启，取消两种文件选择没有写入。按三按钮布局修正导入导出命中点，导出再导入后核对 SQLite 六行及结余 6,242。列表在底栏上方滚动，导入、导出、核对结余三枚按钮均可见。
- 八份 ZIP 摘要逐项核对通过。加入失败用例调度后重新打包，逐文件比对，只有 Studio 包内的 windows_regression.py 改变。独立 SDK、五个应用和交互包内容一致。

### 实窗复验

- M16 至 M22 分别运行 tests 下的 project_selection、property_table、resize、project_views、project_events、project_theme、project_components、debug 八个 Win32 用例，参数见回归入口。均通过。实看行内高度编辑、枚举下拉、设计与拆分视图、焦点轮廓、组件提取与事件转发。调试从 ledger.py 第 36 行单步到 37 行，异常定位到第 45 行。关闭属性、打开属性、拖动 Dock 分隔条分别采样 71、67、65 帧，帧耗时 P95 分别为 3.566、4.488、4.358 ms。
- 按 M24 实际工程命令复跑。更新播放器预览宿主至配套构建，待测试端点空闲后完成双页共享标题、故意失败、源码跳转及音量恢复。实看设备弹层、中英文、均衡器拖动和标题间距。分析程序在页面副本中显示“重新运行分析”，检查波形缩放、频谱、时频、眼图和历史。框架源码、分析和运行时 UI 三项 CTest 通过，使用软件信号。
- Studio 自编辑首次因固定等待过短，保存结果缺最后一位。改为等待输入、撤销和重做的实际光标位置，保存逐字节比对通过。重建工作台资源后新进程显示目标背景色，标题和侧栏图标可读。
- 本机搬移后用随包环境完成新建、修改、预览、运行和重开。S29 全新 Windows、S30 物理 100% 和 200% 及远端执行继续暂缓。本次查询远端没有已注册的仓库执行器，最近三次 Windows 任务仍排队。

## 共享组件复验

在 Studio e1ce85d 的 150% 安装版和上述播放器构建上，按 [M24](m24-windows.md) 的两条音乐测试命令复跑。预览用例先复制页面目录，在副本内验证设置和音效交互，再通过 Studio 打开 SettingsParts.gui，将 SettingsGroup 标题字号从 13 改为 19 并保存。逐字节比对仅此处变化，重启两页预览。语言标题宽度从 154 增至 222 像素，均衡器标题从 106 增至 155 像素，标题下方检查区域像素一致。实看文字未裁切，说明文字、预设按钮与标题分隔清楚。测试结束清理副本，原组件字节未变。另用原始候选配置复跑真实播放器拾取、源码跳转、故意失败定位与修正、重启及音量恢复，均通过。共享组件改动仅在隔离预览中加载。

## 安装版设计器及四个实际项目复验

本次以 Studio `2cbd9f2`、libsimple `9535ab85` 工作区和 simple-music `8a7c3f5` 工作区为基线。框架另有图表、文件选择器改动，播放器另有频谱改动。Windows 11 x64、144 DPI，使用 [M24 五包复验](m24-windows.md#s29-主窗口识别与五包复验) 的同批构建。普通回归入口通过 12 项 CTest、安装打包和共享 DLL 核验。实窗步骤按组执行，未整轮运行 `--desktop 150`。

交互任务增加五个安装版用例。每例创建独立 Windows 桌面，以窗口消息操作实际工作台，使用 PrintWindow 检查客户区。按上节运行普通任务后，可单独复跑以下命令。最后一条在空闲的交互桌面执行，会短暂移动指针。独立桌面运行主题用例时会明确跳过真实悬停。

```powershell
$out = 'build-m6/check'
$exe = "$out/Studio/bin/simple-studio.exe"
foreach ($name in 'dock_documents','structure_commands','grid_designer','property_state','named_style') {
    python -B tests/isolated_win32.py "tests/${name}_win32.py" $exe "$out/$name"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
python -B tests/isolated_win32.py tests/project_theme_win32.py $exe
python -B tests/project_theme_win32.py build-m6/simple-studio.exe
```

- 五项安装版用例在深浅主题通过。实看文档跨组落点和恢复、树菜单与多选焦点、Grid 行列尺寸和跨度、属性折叠及列宽、小数步进到 161.25、共享样式引用弹层和源码定位。开发构建复跑多选、行内输入与枚举、视图切换、Lua 绑定事件、组件提取及转发、Python 动作调试。核对第 37 行暂停和第 45 行异常画面。
- 主题测试改为在按钮内部核对指定颜色。独立桌面发送鼠标移动消息未显示目标悬停色，保留交互桌面的系统指针检查。开发构建实测悬停为 `#91cdee`。加入额外状态样式后，系统拒绝移动指针，最终版仅在独立桌面复验。最终包一次在松开刷新后立即发 Tab，未出现焦点色。增加松开后的画面检查，确认模拟失败仍为普通底色再发 Tab。连续三轮通过，实看刷新按下为深蓝，Tab 转到模拟失败后显示浅蓝焦点底色和边框。首次禁用色在深色主题过亮，样例改用当前主题背景和前景，复测两种主题下取消按钮均跟随主题。未复测最终版物理悬停和 M17 窗口边缘拖动性能。
- 账本结果见 M24。开发构建在副本中修改工作台底色并重建，重开后标题栏和侧栏变色。仪器分析程序使用配套测试树中的软件信号，实看重新运行、波形缩放、频谱、时频色标、眼图和历史，框架的源码、分析及运行时 UI 三个 CTest 通过。未连采集硬件。
- 播放器设置和音效页复测中英文、深浅色、设备弹层、均衡器拖动、重启和撤销。共享标题宽度分别从 154、106 增至 222、155 像素，未挤压下方控件。安装版用静音测试候选和独立资料复跑 F11 拾取、F4 跳转、F2 回归、失败定位和草稿保护，音量从 65 改为 37，故意断言 38 后修正并恢复 65。
- 本机为单屏 150%。本次查询仓库的自托管执行器数量为零，最近三次 Windows 工作流仍在排队。未调度远端任务。全新 Windows、100% 和 200% 物理桌面和远端执行器继续待验。

## 安装版文档、设计器与四类项目复验

Studio `b955dd9`，libsimple `6aae3188` 工作区，simple-music `8a7c3f5` 工作区。Windows 11 x64、144 DPI，Studio 使用 MSVC Release，播放器使用其配套的 MinGW SDK。框架工作区另有图表和文件选择器改动，播放器另有频谱改动。使用上文的执行器配置和普通任务生成安装包。分析示例、测试和运行库需从同一构建树生成，按该树的 STUDIO_RUNTIME_DIRS 设置进程 PATH。播放器更新 SDK 后重新构建 music-studio-preview 目标。

```powershell
$out = 'build-m6/check'
$exe = "$out/Studio/bin/simple-studio.exe"
$env:MUSIC_GUI = (Get-Content $env:MUSIC_PROFILE -Raw | ConvertFrom-Json).environment.SIMPLE_MUSIC_TEST_GUI_ROOT
foreach ($name in 'documents','property_keys','canvas_visibility','component_navigation','collections','blank_page') {
    python -B tests/isolated_win32.py "tests/${name}_win32.py" $exe "$out/$name"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
python -B tests/isolated_win32.py tests/self_host_win32.py $exe "$out/self"
python -B tests/isolated_win32.py tests/project_music_preview_win32.py $exe $env:MUSIC_GUI $env:MUSIC_PREVIEW "$out/music"
python -B tests/isolated_win32.py tests/project_music_win32.py $exe $env:MUSIC_PROFILE "$out/music"
python -B tests/isolated_win32.py tests/analysis_win32.py $exe "$env:LAB_BUILD/bin/libsimple_native_gui_analysis_workbench.exe" "$out/lab"
ctest --test-dir $env:LAB_BUILD --no-tests=error -R '^(image_service_contracts|native_gui_(source|analysis_workbench|runtime_ui))$' --output-on-failure
```

- 新增六组安装版用例，深浅主题通过。实看图标预览与文本状态栏、差异弹层、筛选后键盘焦点与格式错误、画布隐藏和树中锁定标记、组件引用菜单、表格列标题修改和空白页搭建后重开。跨组拖动另在开发版复测。普通入口 CTest 12/12，检查了 150% 入口的命令分派、编译器和输出目录。本次按组执行实窗测试，没有连续跑完全部 150% 步骤。
- Studio 自编辑副本撤销、重做、保存、重建和重开通过，实看深绿标题栏、侧栏和状态栏。播放器旧预览宿主首次异常退出，重建后中英文、深浅主题、设备菜单、均衡器读数、撤销与共享标题改动通过。标题宽度从 154 增至 222 像素、106 增至 155 像素，下方控件未移动。静音候选用临时资料复测拾取、源码定位、故意失败、修正与音量从 65 改为 37 后恢复。
- 分析副本首次缺少运行库搜索路径，补齐后窗口出现，首帧采集未返回，终止此次副本。重新联编分析程序和配套测试后通过。实看“重新运行分析”、波形放大前后、频谱峰值、时频色标、眼图和历史。软件信号 16384 点，RMS 1.00166 V。框架四项 CTest 通过，未连接采集硬件。账本和交付复测见 [M24](m24-windows.md)。
- 本机 100% 和 200% 参数均在检测到 144 DPI 后退出。查询仓库自托管执行器为零，最近三次 Windows 工作流排队中。未切换系统缩放，未提交远端任务。物理 100% 和 200%、全新 Windows 与远端实跑继续待验。
