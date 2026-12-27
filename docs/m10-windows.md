# M10 Windows x64 交付验收

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

Studio 基线 `266fd17` 后的 M10 工作树，libsimple `1a46a9d5`。Studio 和 SDK 版本 0.1.0，五个示例应用版本 1.0.0。环境为 Windows x64、MSVC Release、CPython 3.14、软件渲染、150% 桌面缩放。沿用 [M8 安装](m8-windows.md)、[M9 发布](m9-windows.md) 和 [M6 部署](m6-windows.md)。本机通过，S29 与 S30 仍有外部环境待验收。

## 构建与普通 CI

使用 M8 的开发终端、模块目录和已配置构建树。各次输出选择新目录。先构建实际依赖，再从同一批产物安装 SDK。分开的 SDK 与工作台须匹配。普通 Windows CI 可执行下列命令，任一命令失败立即终止。仓库提供可运行入口，未接入托管执行器。

```powershell
$env:PYTHONUTF8 = '1'
$env:STUDIO_BUILD = Join-Path $PWD build-m6
$env:STUDIO_SDK = Join-Path $PWD build-m6/sdk/lib/cmake/libsimple
$studio = 'build-m6/Studio-0.1.0-win64'
$python = Join-Path $env:STUDIO_PYTHON_HOME python.exe
cmake --build build-m6 --target _deps/libsimple/all simple-studio studio-script-examples studio-frame-target studio-level-preview studio-source-target
cmake --install build-m6/_deps/libsimple --prefix build-m6/sdk
& $python -B tools/portable.py build-m6 $studio build-m6/modules
python -B tools/windows_delivery.py build-m6 "$studio.zip" build-m6/sdk build-m6/ci
```

检查器离屏测试随 CTest 执行。交付工具检查 Studio ZIP 摘要、压缩数据、入口和 SDK 的核心 DLL。初次无图形会话时只输出两个开发包。交互验证完成后，增加下节的 samples 参数，核对五个应用的资源清单、启动镜像摘要和每轮用例。最终目录包含 manifest.json、Studio ZIP、SDK.zip、五个应用 ZIP 和独立启动脚本。清单核对内容，不提供发布者身份验证。

## 交互式 Windows 会话

测试进程另需 pywin32 和 Pillow。使用开启了 Studio 联调的音乐测试构建，MUSIC_PROFILE 的测试、静音和自动化标记均须启用，测试自行指定独立资料目录。

```powershell
$exe = "$studio/bin/simple-studio.exe"
python -B tests/installed_win32.py "$studio.zip" build-m6/sdk build-m6/studio-frame-target.exe build-m6/acceptance
python -B tests/relocated_win32.py "$studio.zip"
python -B tests/recovery_win32.py $exe
python -B tests/self_host_win32.py $exe build-m6/self
python -B tests/project_music_preview_win32.py $exe $env:MUSIC_GUI $env:MUSIC_PREVIEW build-m6/music
python -B tests/project_music_win32.py $exe $env:MUSIC_PROFILE build-m6/music-run
python -B tests/release_panel_win32.py "$studio/bin" build-m6/samples
python -B tools/windows_delivery.py build-m6 "$studio.zip" build-m6/sdk build-m6/delivery --samples build-m6/samples
& ./build-m6/delivery/clean_windows.ps1 -Output 'build-m6/隔离 启动'
```

本机结果如下。

- CTest 5/5、S12 全套通过。安装版解压到中文及空格目录后，限制 PATH 并将 SDK 和构建变量指向无效位置。用随包工具新建 Lua 仪表盘、改按钮、预览、点两次、重开工作区。实机源码仍在磁盘上。工作台编辑自己的页面副本，保存后执行同一个 studio-ui 构建目标，再重开并预览。重建时发现并补齐 Workbench.preview.json。
- 跨文件组件提取、撤销、重做、进程中断后恢复及外部冲突保留全部通过。音乐设置与音效页实际预览、编辑重启、备用语言及撤销通过。拾取、源码跳转、主动制造失败、修正与重新启动通过。音量从 65 调到 37，断言 38 触发预期失败，再修复并恢复到 65。
- 项目中心发布五包，两轮共十次实窗交互通过。两个计数器均到 2，账本 SQLite 跨进程保留记录，打开与保存对话框分别取消后记录不变，中文空格路径导出和重新导入成功。混合波形暂停、恢复及 32 根柱形核对通过。复核了生成模板、按钮标题居中、明暗主题、焦点及缩小窗口滚动。运行记录位于样例输出各项目的 build-release-windows 下，按 release.log、result/status.json、run-N/startup.log 和 results 中的 case.log 排查。
- Windows 系统对话框复用桌面服务的窗口身份、异步完成队列和取消规则。平台测试覆盖单窗排他、主动取消、重复取消和唯一终态。独立启动脚本在受限 PATH 下逐一解压五包，使用 start.cmd 核对窗口和退出码。

## 尚需外部环境

S29 在全新 Windows x64 系统仅复制五个应用 ZIP、manifest.json 和 clean_windows.ps1。使用允许执行本地脚本的 PowerShell 运行上述启动检查，再分别运行 start.cmd 复测计数器、账本持久化和导出、波形暂停恢复。不要预装 Studio、SDK、开发机 Python 或编译器。当前机器没有可用的全新 Windows 实例。

S30 需在 100% 和 200% 物理桌面分别执行同一批交互脚本并查看画面。96 和 192 DPI 离屏覆盖不计入这两次。公开发布、签名、自动升级及其他平台均未执行。
