# M24 Windows 实际项目验收

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

Studio 4a684d6 加本阶段草稿恢复及验收脚本，libsimple 753ccb9d，simple-music 8a7c3f5 工作区已有联调构建。Windows 11 x64，150% 物理桌面，MSVC Release。使用 [M23](m23-windows.md) 的构建和发布步骤，最终工作台名为 Studio24Final，交付目录为 build-m6/delivery24final。恢复提示修复后重新打包工作台，复用同一 SDK 和五个已完成两轮回归的独立应用包。交付清单由工具生成，保留在构建目录。

## 复跑

使用交互式桌面和新的输出目录。音乐工程需启用测试、静音和自动化，指定测试页面目录、预览宿主及候选配置。分析示例需将对应构建的 DLL 目录加入进程 PATH。

```powershell
$exe = 'build-m6/Studio24Final/bin/simple-studio.exe'
python -B tests/recovery_win32.py $exe
python -B tests/self_host_win32.py $exe build-m6/self24final
python -B tests/project_music_preview_win32.py $exe $env:MUSIC_GUI $env:MUSIC_PREVIEW build-m6/music24final
python -B tests/project_music_win32.py $exe $env:MUSIC_PROFILE build-m6/music24-run
python -B tests/analysis_win32.py $exe "$env:LAB_BUILD/bin/libsimple_native_gui_analysis_workbench.exe" build-m6/lab24b
ctest --test-dir $env:LAB_BUILD -R '^native_gui_(analysis_workbench|source|runtime_ui)$' --output-on-failure
python -B tools/windows_delivery.py build-m6 build-m6/Studio24Final.zip build-m6/sdk23 build-m6/delivery24final --samples build-m6/samples24
```

## 实窗和功能结果

- [x] 记账。Python 独立包第一轮在编辑窗保存新分类和金额，第二轮用 SQLite 核对持久化。取消打开和保存均未改变记录。导出至中文空格路径，重新导入后新增记录数符合预期。实看主窗、编辑窗、列表与页脚。导入六行后列表在自己的区域滚动，两枚 CSV 按钮完整保留，未挤出底部。两个计数器分别验证 Lua 和 Python，未将 Lua 计数器当成完整账本。
- [x] 播放器。在隔离资料中验证设置与音效页的中英文、深浅主题、输出设备下拉、均衡器预设和拖动读数。实看菜单层次、标签与滑块、备用尺寸和按下读数。草稿重启预览，撤销后原文件字节一致。实跑 F11 拾取、F4 返回设置源码、F2 三步回归。故意请求不支持的动作，确认定位到失败节点。独立进程把音量从 65 改成 37，断言 38 失败后改回正确断言，最后恢复 65。未动日常资料。
- [x] 仪器分析。用安装版修改真实 AnalysisWorkbench.gui 副本中的运行按钮文字，保存并从副本启动原生分析程序。实看重新运行分析、波形缩放、视口选区、频谱、时频色标、眼图和历史。主通道 16384 点，初始 RMS 1.00166 V，频率 1593.53 Hz。切换页签后曲线、坐标、单位和选中状态可辨。框架分析工作台两例 111 项断言通过，覆盖参数冻结、归档重开和导出。训练信号来自软件，未连接物理采集设备。该程序使用配套运行库，未纳入五个独立应用 ZIP。
- [x] Studio 自身。副本内把 Chrome 深色背景从 #1c2029 改为 #174347，撤销、重做、保存，逐字节比较，执行 studio-ui 目标，重开后在新预览进程检查目标色像素。实看标题栏、侧边栏和状态栏变色，图标及工具文字清晰。由外部 CMake 执行资源重建，预览不装载工作台控制器。另复现提取后异常退出，修复实例误报未知控件、恢复提示被覆盖，复测冲突未覆盖外部文件。
- [x] 本机持续回归。Studio CTest 11 项通过，框架源码、运行时与分析三个测试目标通过。搬移、独立工具、七份 ZIP 和共享 DLL 核验通过。截图和日志由上述命令重建，未提交运行产物。

## 本轮暂缓项

以下项目保留为后续验收，不计入本轮通过项。

- [ ] S29 独立全新 Windows。当前只在开发机执行了受限环境启动和两轮应用交互。
- [ ] S30 的 100% 和 200% 物理桌面复测。当前会话只能证明 150% 实测结果，未执行其他平台验收。
- [ ] S30 远端 CI 实跑。[持续回归工作流](s30-windows.md) 已在本机验证，未调度远端执行器。

## S29 独立交互验收包

以 Studio 141177e 的安装包和测试、libsimple 753ccb9d 为基线。复用发布面板的部署器、回归计划和 Windows 交互用例。交付工具新增 interaction.zip，含独立测试解释器、观察程序和测试脚本。五份应用 ZIP 内容不变。生成交付目录时仍需开发环境。

```powershell
python -B tools/windows_delivery.py build-m6 build-m6/Studio24Final.zip build-m6/sdk23 build-m6/delivery29 --samples build-m6/samples24
```

在目标机仅复制五份应用 ZIP、interaction.zip、manifest.json 和 clean_windows.ps1 至同一目录。保留交互式桌面，在可信交付目录运行以下命令，输出目录每次使用新名称。无需安装 Studio、SDK 或系统 Python。

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\clean_windows.ps1 -Output ".\独立 验收1" -Interaction
```

脚本先逐包核对摘要、通过 start.cmd 启动并正常关闭，之后才解压独立测试环境。加上 -Interaction 后每包另行部署、连续运行两轮，共用该包自己的数据目录。应用 PATH 仅含系统目录。检查每包的 `<kind>-interaction/status.json` 和 run-1、run-2 下的 results/results.json。启动日志为 startup.log，交互日志及截图位于 results/deployed/main/interaction。任一用例失败时命令以非零状态退出。

本机 Windows PowerShell 5.1 限制 PATH 后复测，五包启动与退出通过，十轮结果逐项核对通过。实际查看原生仪表盘、Lua 和 Python 计数 2、混合波形恢复后的 32 根柱、账本编辑窗和导入后的列表与页脚，两枚 CSV 按钮均可见。桌面 3840 × 2160，144 DPI。此结果只覆盖开发机，独立全新系统仍待复测。

## S29 主窗口识别与五包复验

Studio `2cbd9f2` 加本次验收修复，联编 libsimple `9535ab85` 工作区，Windows 11 x64、MSVC Release、144 DPI。框架工作区另有图表和文件选择器改动。本次从同一构建树生成 SDK、Studio 和五份 1.0.0 应用，未复用旧样例 ZIP。使用 [S30](s30-windows.md) 的执行器环境，在仓库根目录按以下命令重建，输出目录须为空。发布时保留 `STUDIO_PYTHON_HOME` 指向开发用 CPython，目标机无需设置。

```powershell
$out = 'build-m6/check29'
python -B tools/windows_regression.py build-m6 $out
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
$env:STUDIO_SDK = (Resolve-Path "$out/sdk/lib/cmake/libsimple").Path
python -B tests/isolated_win32.py tests/release_panel_win32.py "$out/Studio/bin" "$out/samples"
python -B tools/windows_delivery.py build-m6 "$out/Studio.zip" "$out/sdk" "$out/delivery" --samples "$out/samples"
& "$out/Studio/bin/python.exe" -B tests/isolated_win32.py tests/release_errors.py "$out/delivery/lua-1.0.0.zip"
```

- 按上节复制交互验收所需文件并运行 Windows PowerShell 5.1 命令。原脚本在独立桌面发现窗口后关闭失败。同一个原生进程有两个无标题输入提示窗和一个 Studio Native 窗口，系统推断的主窗口标题为空。向实际应用窗口发送关闭请求后进程正常退出。脚本改用系统 UI Automation，先按解压后的程序路径找进程，再按进程号与样例标题定位顶层窗口，关闭后仍检查启动命令退出状态。标题来自五个固定样例，变更时与交互用例一并维护。
- 项目中心发布五包并各跑两轮，检查八份归档、运行镜像与共享 DLL。Lua 取消重打包后旧包保留。十个负例覆盖缺包、版本错误、资源损坏、启动错误、断言失败、错误架构、缺少 Python 导入、规则模块依赖、资源登记和页面。首次单独运行负例漏设开发用 Python 路径，补齐后复跑全部通过。
- 在本机独立桌面运行脚本，应用仅使用系统 PATH。五包均正常启动与退出，再次各跑两轮交互。实看仪表盘、两个计数器的 2、暂停恢复后的 32 根柱、账本编辑窗、三条记录和导入后的滚动列表。重启读回新分类，取消两个文件选择器未改动记录。中文空格路径导出再导入后余额为 6,242，导入、导出与核对余额仍可见。独立桌面与开发机共用操作系统，S29 全新 Windows 保持未验收。
- 格式化后在只有五个应用包、interaction.zip、清单和脚本的目录，通过中文空格路径再次运行。逐项核对十轮交互报告与镜像摘要。重打 Studio 包并逐文件比较八个归档，仅 Studio 内的 clean_windows.ps1 改变，交付目录中的脚本与复验版本一致。

## S29 命令完成与重复点击

Studio `b955dd9` 加本节诊断和回归脚本，联编 libsimple `6aae3188` 工作区。Windows 11 x64，MSVC Release，144 DPI。其他三个实际项目见 [S30](s30-windows.md)。复跑沿用上节命令，在启动项目中心前明确选择编译器。独立桌面只隔离窗口，仍使用开发机系统。

```powershell
$env:CC = 'cl'
$env:CXX = 'cl'
```

1. 首轮原生样例使用了 PATH 中的 MinGW 编译器，链接 MSVC SDK 失败。指定 MSVC，在新目录重新生成全部样例。项目中心完成五包发布和每包两轮交互，核对 Lua 重打包取消及恢复、十种错误归因。后续在 Windows 回归入口为子进程设置同一编译器。
2. Windows PowerShell 5.1 独立目录复测时 Python 计数器第二轮停在 1。日志只记录一次 increment，count 属性在命令结束之前发布。原观察脚本看到属性变化即再次点击，存在按钮仍忙的时间段。沿用 Diagnostics 解析 busy，补测属性已变化但结束行尚未读完的状态。计数器先等初值 0，后续点击和混合波形暂停恢复同时核对目标值与命令结束。保留原有超时，移除固定的恢复等待。
3. 初版对所有等待都检查忙碌状态，导致账本选择器无法操作。文件对话框等待用户选择时，所属命令仍在执行。将空闲条件仅用于连续按钮操作，保留对话框的窗口查找与关闭断言。测试中使用相同的五个应用 ZIP，重打工作台和交互观察包，逐字节核对应用包未变。单独复跑 Python 三组双轮均通过，收窄条件后另测账本、Python、Lua、混合波形各两轮。
4. 最终 CTest 12/12，核验八份 ZIP 的 SHA-256，交互观察包内的诊断模块和用例与源码一致。使用只含五包、观察包、脚本和清单的中文空格路径，Windows PowerShell 5.1 启动及退出五包，十轮交互逐项核对结果与运行镜像摘要通过。实看原生仪表盘、两个计数器的 2、恢复后的 32 根波形柱、账本编辑窗和滚动列表。重启保留新分类，取消选择器未修改记录，导出再导入后余额为 6,242，页脚三个按钮完整可见。此项仅为本机隔离复验，S29 全新 Windows 尚未验收。
