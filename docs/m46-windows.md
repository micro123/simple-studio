# M46 多语言编辑与代码智能

Windows 11 x64、MSVC Release、144 DPI。基线为 Studio 2e18647 加本阶段改动、libsimple b3c47c03。

## 使用

在工作台打开 [组件项目](../examples/project/Main.gui)。可按 Ctrl+Shift+P 搜索下列命令。

- Ctrl+M 折叠当前行下面缩进更深的内容，或折叠所选多行。再按一次展开。一个文档同时折叠一段，编辑时展开。Ctrl+I 和 Ctrl+Shift+J 以四个空格增加或减少整行缩进。Ctrl+K 在相邻配对括号间跳转。GUI 使用正式词法，脚本按现有着色器跳过注释和字符串，复杂长字符串和预处理宏不承诺精确匹配。
- Ctrl+J 显示 GUI 控件、属性类型、项目组件的输入和事件。F12 和返回在引用与定义间往返。将光标放在 Heading 上，Ctrl+Alt+Q 查询组件引用，Ctrl+Shift+R 打开重命名命令，追加新名称并回车。删除导入后保存，再在未解析的 Heading 上按 Ctrl+Alt+M 预览补入唯一组件定义的导入。拒绝重名、重复、循环及无法核对的导入图。已有错误路径需先修正。
- 工程级命令先保存。在项目中心检查差异后应用，使用“整体撤销”恢复最近一笔事务，回工作台按 F5。Ctrl+Shift+H 的代码正则替换覆盖 Python、Lua 和 C/C++ 源码，GUI 独立选择原文或正则。代码替换是文本操作，提交前需检查注释和字面量。Ctrl+Alt+V 查看当前草稿与磁盘差异。
- 仅对可信项目配置本机程序绝对路径。工作台和独立编辑器使用 STUDIO_PYRIGHT、STUDIO_LUA_LS、STUDIO_CLANGD。工作台 Ctrl+J 查询当前草稿，F12 定位项目内定义，Ctrl+Alt+N 取当前文件首次发布的静态诊断。没有配置服务时保留本地符号补全和跳转。跨文件分析以其他文件的磁盘版本为准。Ctrl+Alt+F 对脚本和原生草稿使用 STUDIO_RUFF、STUDIO_STYLUA 和 STUDIO_CLANG_FORMAT，对 GUI 打开正式解析后的缩进差异。
- [计数应用](../examples/counter/Main.gui)切到拆分视图，选择 Count.Text 绑定和 Increment 的 Click 动作，保存后在宿主点击按钮。F7 启动独立预览，编辑语法错误时观察“保留画面”版本，撤销后自动更新。

## Windows 验收

在源码联编目录完成下列检查。外部服务和格式化工具由环境提供，脚本宿主使用与编译时匹配的 Python。实窗使用隔离桌面消息、按键和窗口截图。没有复测物理跨屏缩放、全局前台抢占或独立安装包。

```powershell
$exe = 'build-m6/simple-studio.exe'
$hostExe = 'build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe'
$python = Join-Path $env:STUDIO_PYTHON_HOME python.exe
ctest --test-dir build-m6 -R '^studio_(project_index|design_commands|project_tools)$' --output-on-failure
python -B tests/isolated_win32.py tests/source_workbench_win32.py $exe build-m6/m46
python -B tests/isolated_win32.py tests/language_server_win32.py build-m6 $python
python -B tests/isolated_win32.py tests/project_editing_win32.py $exe
python -B tests/isolated_win32.py tests/project_events_win32.py $exe $hostExe
python -B tests/isolated_win32.py tests/replace_win32.py build-m6 $python
python -B tests/isolated_win32.py tests/live_win32.py $exe
```

- libsimple 的 Clang 公开头、MSVC 构建和 native_gui_controls 通过。Studio 三项 CTest 通过，包含外部版本冲突、属性修复、组件名冲突、导入、格式化与逐字节回退。
- 以上七组实窗通过。深浅主题都确认折叠省略号和原行号、跨行着色、键盘选择、鼠标焦点、补全面板及静态诊断区可读。首轮全选缩进时滚到长注释末尾，改为保留选区起点可见。无末尾换行的文件曾在差异中连行，修正后分别显示标记。复看列表和差异滚动区，工具按钮不遮挡源码输入。测试中修正独立编辑器跨窗按键对象及隔离桌面无法切前台的假设。
- 两页重命名先预览，再写入定义和两处引用，保留同名注释，整体撤销逐字节相同。删除导入再修复、查得三处、重开索引无问题。三类代码正则替换后整体撤销。三种语言服务均在独立编辑器用草稿补全再跨文件编辑定义。工作台复核 Python 补全、跳转、格式化保存和故意漏括号的诊断，Lua 和 C++ 另以服务进程核对格式化和语法错误。
- 在真实 Lua 应用验证模型与动作。错误 JSON 和错误 GUI 分别保留同一预览进程、控件输入和颜色，修复后恢复自动更新。仅开发版 Windows 验收。
