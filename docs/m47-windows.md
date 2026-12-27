# M47 一体化调试

Windows 11 x64、144 DPI、MSVC Release。基线 Studio 4ab51eb 加本阶段改动，libsimple 1e29e3e6。只对可信工程执行。动作调试、运行取样和实际运行都会执行项目代码。

## 工作台

- 打开多窗口账本，按 Ctrl+Alt+O。工具栏可检查、构建、调试、单步进入、继续、停止和查看问题。输入框接受动作、断点行、JSON 参数数组和可选监视。Python 输入 `add 140,142 [] | self.draft,self.window`，Lua 输入 `add 75,76 [] | self.draft,self.window`。行号随模板变化，0 表示停在入口。监视支持标量变量名和 self 字段，不执行任意表达式。暂停时查看项目堆栈、当前帧变量和监视，Ctrl+F11 单步越过。异常保留现场直到继续或停止。运行到未处理异常时 Python 也能在异常栈上检查变量，此时继续会退出。
- Python 复用 bdb。Lua 工具进程使用 STUDIO_LLDEBUGGER 指定的 lldebugger.lua 及 Lupa 的 Lua 5.4 模块，STUDIO_LUPA 可指定模块目录。实测调试器 0.3.3 在 Lua 5.5 加载时拒绝给循环常量赋值，保留依赖原样。Lua 调试支持同步动作，执行模型启动，不能假定 5.5 专用语法和所有库在 5.4 可用。应用宿主仍使用 Lua 5.5。两种语言的动作调试均为独立调用，提供属性发布替身，计时器、异步服务、窗口和实际业务生命周期使用完整宿主。
- Ctrl+Shift+M 在同一列表筛选当前语法、属性、语言、构建、取样和动作异常，显示文件、行和文档版本。Enter 定位，修改后旧版本不再列出。F8 保留页面下一问题操作。构建和运行前保存文档，定位前核对磁盘时间和草稿。工程级输出没有源码位置时留在输出区。
- 在工具栏输入 Summary 后按 Ctrl+Shift+F10，采集启动窗口两帧后退出。项目中心输入 `inspect Summary` 并回车可连续观察。查看实际布局、字号、前景、背景、绑定状态与求值次数以及业务回调耗时。依赖按宿主提供的标记显示，模型标量需显式指定 STUDIO_OBSERVE。未布局、未匹配、截断各有提示。
- C++ 使用外部调试器。STUDIO_NATIVE_DEBUGGER 为程序绝对路径与前置参数组成的 JSON 数组。debug-native 传入已构建的程序或带应用快照的宿主，等待外部调试器结束。没有内置原生断点引擎。

## Windows 实窗与复跑

按 M39 准备编译终端和开发依赖。使用隔离数据目录。以下命令中的 Python 驱动需有窗口自动化依赖，应用解释器为 CPython 3.14。准备上面的 Lua 调试配置后运行。

```powershell
$exe = 'build-m6/simple-studio.exe'
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
$env:Path = "$env:STUDIO_BUILD;$env:STUDIO_PYTHON_HOME;$env:Path"
python -B tests/isolated_win32.py tests/debug_workbench_win32.py $exe build-m6/m47/test
python -B tests/isolated_win32.py tests/console_win32.py $exe build-m6/m47/console
ctest --test-dir build-m6 -R '^studio_(project_tools|model_lua|offscreen_counter_lua|offscreen_books_python)$' --output-on-failure
$env:STUDIO_NATIVE_DEBUGGER = ConvertTo-Json -Compress -InputObject @((Get-Command gdb).Source,'--batch','-ex','run','--args')
python -B tools/studio_project.py debug-native $env:STUDIO_PROJECT --frames 2 --diagnostics
```

- 在深浅两套工作台和项目中心实看工具栏、定位高亮、长行横滚、堆栈、变量、键盘筛选、鼠标焦点和问题弹层。修正状态栏重复显示多行错误、监视值二次转义及几何小数过长。复验断点、逐过程、进入 navigate 的两层栈、异常暂停及停止，两个引擎均跟踪新分类草稿。用相同宿主检查两种账本的 Summary。GDB 在真实 Lua 账本宿主上运行两帧并正常退出。
- 对临时账本分别注入错误 GUI 标记、未知绑定、缺失资源、Lua 入口错误及 C++ 编译错误。语法草稿撤销，其余经定位修复保存，复跑取样或重建。核对修复后旧诊断移除，重开混合工程恢复文档、选区、滚动和停靠。另用无效规则实测 Python 和 Lua 异常。
- 首轮发现关掉项目中心后一次普通账本宿主残留。沿用发布工具的作业对象，在启动子进程前增加就绪握手。复跑两种账本验证关窗和工程目录释放。隔离桌面用窗口消息和截图，不覆盖物理跨屏、前台切换、独立安装包和其他系统。
