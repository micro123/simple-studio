## M23 Windows 发布与依赖检查

Studio 5facb58 加本轮修正、libsimple 753ccb9d，Windows 11 x64、MSVC Release、Python 3.14、桌面 150%。沿用 [M10](m10-windows.md) 的环境和顺序。先构建所有消费者和宿主工具，安装同批 SDK，STUDIO_RUNTIME_DIRS 优先使用与 SDK 链接库一致的运行库。以下命令从已配置构建树的开发终端运行，输出目录需未使用。

```powershell
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
$env:PYTHONUTF8 = '1'
cmake --build build-m6 --target _deps/libsimple/all simple-studio studio-script-examples studio-frame-target studio-level-preview studio-source-target studio-design-tests studio-project-tests studio-layout-tests studio-trace-panel-tests studio-offscreen-models studio-script-models
cmake --install build-m6/_deps/libsimple --prefix build-m6/sdk23
$env:STUDIO_SDK = (Resolve-Path build-m6/sdk23/lib/cmake/libsimple).Path
& "$env:STUDIO_PYTHON_HOME/python.exe" -B tools/portable.py build-m6 build-m6/Studio24 build-m6/modules
python -B tests/installed_win32.py build-m6/Studio24.zip build-m6/sdk23 build-m6/studio-frame-target.exe build-m6/accept24
python -B tests/relocated_win32.py build-m6/Studio24.zip
python -B tests/release_panel_win32.py build-m6/Studio24/bin build-m6/samples24 books lua python native mixed
python -B tools/windows_delivery.py build-m6 build-m6/Studio24.zip build-m6/sdk23 build-m6/delivery24 --samples build-m6/samples24
& ./build-m6/delivery24/clean_windows.ps1 -Output 'build-m6/隔离 启动24'
```

- SDK 安装初次发现工具目录内 reflection.dll 不一致，重新链接工具并部署后通过。交付检查扩展到全部同名 DLL，首次检出两套 ICU 构建。修正运行库搜索目录并重新部署 SDK 同源的两份 ICU 后，32 份共享 DLL 均一致。缺失 native_gui.dll 的负例被安装审计拒绝。
- 更新旧编辑测试的属性网格命中位置，保留纠错、布尔值、字节级撤销及补全断言。最终安装版实窗套件通过，包含中文空格目录、独立 SDK 构建、工作区、设计、属性、翻译、帧和诊断。搬移后仅使用随包解释器验证了 Python 调试、Lua 新建运行和两种三文件预览。
- CTest 11 项全过。项目中心实际发布五包，各两轮回归，另核对取消重打包和部署。实看发布状态、两种计数器的 2、原生页面、混合波形的统计和 32 根柱。账本导入后底部按钮曾被挤出窗口，改为固定页脚、列表占剩余空间，复测两个操作完整可见，增加底部留白和按钮区域像素检查。
- 交付工具核对七份 ZIP、清单及测试镜像摘要。五个 1.0.0 应用均在本机受限 PATH、无效 Python 路径及隔离数据目录下通过启动与退出。未发现已配置的全新 Windows 虚拟机或 Windows Sandbox。S29 全新 Windows 的启动和交互仍未验收。普通与交互测试可复跑，未接入托管执行器。报告与失败画面在构建目录的 accept24 和 samples24 下复跑生成。
