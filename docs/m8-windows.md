# M8 可搬移 Windows x64 开发包

以 Studio `1682e88` 和 libsimple `eb0ab071` 为基线。在 MSVC x64 开发终端先按 [M6](m6-windows.md) 构建，使用与脚本插件匹配的 CPython 3.14。将打包依赖装入单独的空目录。当前 Windows x64 发布另需准备 CPython 3.14.10 的 Windows embeddable package (64-bit)，将原始压缩包放在 `build-m6/python-3.14.10-embed-amd64.zip`，或通过 `STUDIO_PYTHON_EMBED`、`--embed` 指定文件。打包脚本在安装前核对固定 SHA-256。裸 CMake 安装只是中间目录，完整包由下列命令生成。

```powershell
$env:PYTHONUTF8 = '1'
$python = Join-Path $env:STUDIO_PYTHON_HOME python.exe
cmake --build build-m6 --target studio-level-preview studio-source-target studio-frame-target studio-trace-panel-tests
uv pip install --python $python --target build-m6/modules pefile pywin32 pillow markdown-it-py==4.3.0
& $python -B tools/portable.py build-m6 build-m6/M8 build-m6/modules
ctest --test-dir build-m6 --output-on-failure
python -B tests/installed_win32.py build-m6/M8.zip $env:SDK_PREFIX build-m6/studio-frame-target.exe build-m6/M8-accept
```

解压到新目录，从 bin 启动 simple-studio.exe。也可在 bin 运行 `./python.exe -X utf8 -B tools/studio_project.py center .`。开发包带有解释器、模板、脚本后端、资源打包程序及许可。原生和混合项目另需 [S12 独立 SDK](s12-install.md)、MSVC、CMake 和 Ninja。将 SDK 解压到与 bin 同级的 sdk，或设置 STUDIO_SDK 为含 libsimpleConfig.cmake 的目录。可以通过项目中心的 select sdk 指定其他 SDK。

## Windows 嵌入式运行环境

构建仍使用带开发头的 CPython 3.14 x64。交付包使用嵌入包中的解释器、运行库、许可和压缩标准库，扩展模块放在 `bin/DLLs`，Studio 工具依赖放在 `bin/Lib/site-packages`。为了支持脚本目录导入、pywin32 和脚本宿主，采用标准 Windows 目录布局，未分发嵌入包的默认 `._pth`。请在干净的环境中启动，避免设置指向其他解释器的 PYTHONHOME 和 PYTHONPATH。使用随包工具发布 Python 工程时保留压缩标准库，项目额外依赖由发布配置的 packages 指定。

用 `python -B tests/isolated_win32.py tests/relocated_win32.py build-m6/M8.zip` 验证中文路径搬移、受限 PATH、账本发布和两次启动。驱动测试的 Python 需要 pywin32，目标机运行 Studio 无需另装 Python。

## 本机记录

Windows x64 Release，CTest 5/5，包括 12 组模板、冲突、跨文件重命名和撤销、事件生成、账本导入导出及取消回调。源码版用 tests 下的 project_navigation、editing、design、properties 和 preview 的 Win32 脚本复跑，覆盖双主题选择、保存、重开、F8、F9、F10、自身页面预览、错误恢复及预览进程退出。验证时更新了旧的设计器命中坐标、实时预览快照生命周期与诊断格式断言。

搬移到含中文和空格的目录，STUDIO_BUILD 指向不存在的位置，使用随包 Python 和独立 SDK 创建并打包四种仪表盘。源码仍在开发机。[M10](m10-windows.md) 已补测系统文件对话框、跨文件画布提取撤销和中断恢复。全新系统单列验收。

S12 安装测试通过，覆盖 ZIP 摘要、依赖缺项、受限 PATH、项目重开、编辑、设计、资源、帧检查与候选构建回归。
