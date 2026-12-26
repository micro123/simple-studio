# S30 Windows 持续回归

[工作流](../.github/workflows/windows.yml) 在 main 推送时运行普通检查。手动在 main 选择 build 或物理桌面缩放 100、150、200。普通检查和交互检查都使用 [同一入口](../tools/windows_regression.py)。实窗任务先核对主显示器的系统 DPI，档位不匹配时直接失败，不改变显示设置。使用单显示器、已解锁的交互式桌面，每次只运行一套实窗测试。

## 执行器准备

仅限可信主分支的专用 Windows x64 自托管执行器。普通任务标签为 `studio-build`，交互任务标签为 `studio-desktop-100`、`studio-desktop-150` 或 `studio-desktop-200`。交互执行器从用户桌面启动，不作为后台服务运行。构建与运行日志、截图及测试资料保留在本机，分享前须脱敏。下一次检出会清理工作目录。

- 使用 MSVC x64 开发环境，安装 PowerShell 7、Ninja、CMake 和命令行 Python，按 [M8](m8-windows.md) 准备 pywin32、Pillow 和 pefile。独立设置 STUDIO_PYTHON_HOME 指向脚本插件使用的 CPython 3.14 开发安装，STUDIO_CI_MODULES 指向为它准备的模块目录。
- STUDIO_CI_CACHE 指向工作目录外的 CMake 初始缓存脚本。通过 CMake 的 set 命令写入 CACHE，指定 STUDIO_LIBSIMPLE_SOURCE_DIR、CMAKE_PREFIX_PATH、STUDIO_RUNTIME_DIRS，按本机依赖布局补充 OPENSSL_ROOT_DIR、ICU_ROOT、nlohmann_json_DIR 和 vcpkg 安装目录与目标三元组。运行库搜索顺序须与 SDK 一致。不要复制其他构建树的 CMakeCache.txt。
- 实窗执行器另设 MUSIC_PROFILE、MUSIC_PREVIEW、LAB_BUILD。使用配套 simple-music 的静音测试候选配置、预览宿主和已构建分析工作台的 libsimple 测试树。页面根取自候选配置中的 SIMPLE_MUSIC_TEST_GUI_ROOT。分析示例及其测试依赖须能在 PATH 中解析。框架和音乐工程均在工作目录外单独准备，记录所用版本。
- 不在同一机器上并行编译和进行实窗计时。实窗任务会启动本地测试程序和文件选择器，使用隔离资料。

## 本机复跑

从仓库根目录使用 [M23](m23-windows.md) 的已配置 Release 构建树和 modules 目录。每次指定新的输出目录。第一条可在无交互会话运行，第二条包含第一条的全部检查。

```powershell
python -B tools/windows_regression.py build-m6 build-m6/check
python -B tools/windows_regression.py build-m6 build-m6/desktop150 --desktop 150
```

普通任务构建并安装同批 SDK 与 Studio，执行 CTest、离屏用例、包摘要与共享 DLL 检查。实窗任务继续执行安装、搬移、恢复、自编辑、音乐预览与联调、仪器分析、框架测试和五包发布，复跑 [S29 独立验收脚本](m24-windows.md)，再使用同批构建树中的工作台和宿主运行 M16～M22 的多选、拖动、视图、事件、主题、组件与调试专项用例。后续增加的 [M39](m39-windows.md) 和 [M40](m40-windows.md) 用例也在开发构建上运行，需预先关闭同名示例和脚本编辑器，保持桌面空闲。首个失败命令返回非零状态，本地检查终端中的 Running 行定位步骤。执行器在 build-ci 下保留 configure.log 和 regression.log，分别记录配置及回归步骤。CTest 日志位于相应构建树的 Testing/Temporary。实窗截图及日志在输出目录的 installed、self、music、lab、samples 和 isolated 下。ci 目录保存开发包，delivery 目录保存完整交付包。

## 本地验证记录

以 Studio b8f633c 加本次回归入口、libsimple 753ccb9d、simple-music 8a7c3f5 为基线。Windows 11 x64，MSVC Release，单显示器 3840 × 2160、144 DPI。命令行 Python 3.15，随包 CPython 3.14。工作流 YAML 和 PowerShell 脚本在本机解析并分步执行，未向远端推送，也未注册或调度自托管执行器。

- 从空构建目录配置，最初缺少 OpenSSL 路径，补齐执行器初始缓存后编译通过。普通任务通过 11 项 CTest，包含 Lua、Python 计数器及账本三项离屏测试，并核验 Studio 与 SDK。编译仍有已有的 MSVC 异常选项覆盖和 I18n DLL 链接声明警告。
- 首次并行编译另一棵树时，框架 runtime_ui 超过 20 秒。停止并行编译后独立复跑 16.75 秒，串行回归 17.76 秒。保留原超时。Windows PowerShell 5.1 从 pwsh 子进程继承的模块目录导致 Get-FileHash 不可用，恢复其自动模块搜索后五个应用启动和双轮交互通过。
- 实窗初次拖动被旧的测试错误对话框遮挡，窗口宽度没有变化。改用屏幕右侧留出拖动行程，先核对命中窗口。多选测试用真实鼠标点击进入设计视图，保留发送 Ctrl 前的前台窗口断言。分项复测通过。实看两种计数器读数、账本导入后页脚、混合波形、播放器均衡器、分析时频与历史页、工作台重开主题、组件事件面板、调试单步和异常行。
- 以 100 和 200 参数运行时均在构建前检出实际 144 DPI 并退出。该结果仅验证错配拒绝。本轮暂缓 S29 全新系统、S30 的 100% 和 200% 物理桌面复测及远端 CI 实跑。
- 最终在 build-ci 构建树以 final150 为输出目录连续运行完整入口，进程退出码 0。两次 Studio CTest 各 11/11，框架三项目标逐项通过，runtime_ui 17.09 秒。安装、搬移、恢复、四类实际工程及 M16～M22 七项专项用例均通过。独立复核八份 ZIP 摘要与五包十轮交互结果。关闭属性、打开属性和拖动 Dock 分隔条分别记录 69、70、66 帧，帧耗时 P95 分别为 3.431、4.444、4.119 ms。记录为本次构建实测，未设跨设备性能阈值。

## 共享组件复验

在 Studio e1ce85d 的 150% 安装版和上述播放器构建上，按 [M24](m24-windows.md) 的两条音乐测试命令复跑。预览用例先复制页面目录，在副本内验证设置和音效交互，再通过 Studio 打开 SettingsParts.gui，将 SettingsGroup 标题字号从 13 改为 19 并保存。逐字节比对仅此处变化，重启两页预览。语言标题宽度从 154 增至 222 像素，均衡器标题从 106 增至 155 像素，标题下方检查区域像素一致。实看文字未裁切，说明文字、预设按钮与标题分隔清楚。测试结束清理副本，原组件字节未变。另用原始候选配置复跑真实播放器拾取、源码跳转、故意失败定位与修正、重启及音量恢复，均通过。共享组件改动仅在隔离预览中加载。
