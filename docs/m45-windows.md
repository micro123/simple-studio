# M45 数据模型与复杂绑定

基线为 Studio f477841 加本阶段改动、libsimple 2584bd58。Windows 11 x64，MSVC Release，144 DPI。复用 UiSourceBuffer、控件目录、CommandPalette、脚本模型、PreviewSettings、TextBlock 溢出滚动与 CartesianChart。原图例位置仅能从 C++ 选项指定，本轮用同一组枚举与 set_options 提供页面入口。

## 使用

打开 [账本](../examples/ledger/Main.gui)，切到设计或拆分视图。按 Ctrl+Alt+D 搜索字段、选择项、集合项或动作。当前场景和语言的模拟值用于设计，打开面板不会执行脚本。运行时的值以应用诊断为准。用“拖放”选中工具，按住左侧“拖入画布”拖至目标容器，或选择容器后点击“添加”。每次插入都是一笔源码编辑。

- 在 [预览配置](../examples/ledger/Main.preview.json) 的 bindings.fields 设置 label。可写字符串生成表单。显式 setter 接收一个字符串参数，回车写回。没有 setter 的可写脚本字符串用 bind 在输入时写回。声明 script.canEdit 布尔字段后生成的编辑器跟随权限。设计数据中的“只读权限”仅模拟此字段，业务授权由应用执行。
- 集合使用 items 类型，script.Items 对应 repeat row in script.rows。条目用 key 和 title，select 指向接收一个字符串键的命令。选择键标明 role 为 selection。图表使用 role 为 series 的字符串字段，内容为直角坐标系列的 JSON 数组。例子将汇总结果一次交给原生图表。高频原生数据源另见后续联调。
- 选中文字控件并筛选 Text，点击“绑定”。可选单向、双向、条件文本、格式文本或空值替代。布尔分支用竖线分隔，格式使用 {0} 占位，由 tr 呈现。脚本标量投影没有 Null，表单用空字符串表示未填写，不将不存在的字段当作空值。按钮的“事件”可选固定字符串或文本字段作为命令参数。设计时检查字段、命令签名及模拟值，运行时绑定错误从实际宿主定位。

## 复跑

从 Studio 根目录使用 x64 开发环境。沿用 [M44 构建树](m44-windows.md)。测试驱动使用 pywin32 和 Pillow，STUDIO_PYTHON_HOME 指向与脚本插件匹配的 Python。独立桌面输入消息驱动实窗，使用 PrintWindow 和软件渲染查看应用。日志和截图输出在构建树。

```powershell
cmake --build build-m6 --target simple-studio simple-studio-preview studio-project-tests studio-design-tests studio-script-examples -j 1
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
$hostExe = 'build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe'
python -B tests/isolated_win32.py tests/data_tools_win32.py $exe build-m6/m45/tools
python -B tests/isolated_win32.py tests/binding_options_win32.py $exe build-m6/m45/binding
python -B tests/isolated_win32.py tests/project_events_win32.py $exe $hostExe
python -B tests/isolated_win32.py tests/debug_win32.py build-m6 "$env:STUDIO_PYTHON_HOME/python.exe"
python -B tests/isolated_win32.py tests/data_win32.py $exe
python -B tests/isolated_win32.py tests/project_theme_win32.py $exe
```

## 结果与限制

- 在深浅主题从工具箱分别拖入可编辑表单、收支记录和收支对比，核对目标线、树缩进与动态只读标记、选区、文档修改状态、注释、三次撤销、重做、保存与重开。测试在临时副本保留操作行和汇总字段。实看空、正常、50 行、长文、中文与英文、只读；在原始账本复跑加载中、读取失败和恢复。模拟列表只替换样本行，独立汇总字段不重新计算。
- 初版长标题换行后下半行被裁掉，改用单行 TextBlock 和 ScrollOnOverflow，保留按钮命中。收入改为 100 时图例盖住支出柱，生成图表现在用 OutsideRight。复验 440 dp 宽的图表，图例位于绘图区外，蓝橙两柱均可读。初版宿主仍带旧 DLL，找不到 Series，重建 studio-script-examples 后通过。并行复制 DLL 出现共享冲突，改为串行部署。默认渲染的独立桌面捕获曾全白，实看使用软件渲染。
- [Python 模型](../examples/ledger/ledger.py)及 [Lua 固定测试模型](../tests/fixtures/bound_ledger.lua)使用同一份生成页面。两者均选择第一行，改为 100，回车提交，新增、删除、筛选支出、恢复。宿主逐次报告结余 3122、22、21、22、−78、22，检查实际金额焦点、列表、汇总与图形更新。Lua 测试使用合成会话数据，未涉及持久化。
- 实看条件结果、格式化后的金额、空字符串替代命令、事件参数及错误纠正。遗漏占位符时弹层保留，修正后保存。五步撤销还原原文。原事件面板的候选编号被下一组绑定选项复用，搜索 script.count 误选格式文本，改为切换来源时清除旧选区。复跑计数器的选中项、绑定源码、Lua 点击和像素变化。未增加物理 DPI 或其他平台验收。
- Studio CTest 12/12，包含缺失字段、类型不匹配、无参选择命令和只读场景。框架 native_gui_runtime_ui 通过，覆盖图例位置的页面读写及非法值拒绝。首次运行缺少依赖，在 PATH 中加入同批运行库后通过。Clang 检查公开头，MSVC 编译，通过后保留既有 DLL 声明警告。
