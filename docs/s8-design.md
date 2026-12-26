# S8 静态设计画布

> 本文保留 S8 首版的范围和验收记录。现行拖放、组件、快捷键与保存规则见 [M2 画布与多文件设计](m2-design.md)。

打开 `examples/editing/Main.gui`。按 Shift+F9、选择视图菜单的「设计画布」或点击左侧「设计」。上方显示工具箱、控件树和实际挂载的页面，下方保留源码与属性。画布接管设计输入，点击控件只改变选区。退出设计模式会恢复属性栏的引用区。

1. 点画布上的 Continue。控件树、源码和属性会定位到 Action 按钮。
2. 从树中选择 Dashboard。工具箱可选按钮、文字、纵向容器、横排和输入框，点击添加写入子节点。
3. 选择新增节点，用上移和下移改变同级顺序。删除当前节点后选中父级。也可以在源码和属性中编辑。
4. 用工具栏撤销、重做，Ctrl+S 保存，关闭并重新打开核对顺序和画面。

## 设计范围

[设计控制器](../src/design.cpp) 使用 NativeGui 的作用域设计输入、成功帧版本、节点来源和 Inspector 选框。画布与编辑器共用文档。添加、删除和移动分别由 `insert_template`、`erase_node` 和 `move_before` 验证和执行。属性仍通过相同的类型化文档命令写入。每次结构操作是一笔可撤销事务。

只接纳能在内置上下文独立挂载、无导入、无动态结构的单组件文档。画布高度为 360 dp，可滚动。当前按同级顺序移动，未提供自由拖放、跨父级重排或动态节点编辑。语法错误、挂载失败或诊断快照不全时停止结构编辑。自定义宿主与多文件页面继续使用独立预览。

## Windows 验收

从 Studio `5d2964b` 和 libsimple `3b423e42` 起，在 Windows x64 MSVC Release、150% 缩放验证。核对 1080 × 740 和 920 × 560 dp，深浅主题、键盘选择、焦点和禁用样式、鼠标命中、画布描边、滚动与下拉浮层。最初工具箱挤掉了添加按钮，小窗的引用区挤压属性列表。约束工具箱宽度，设计时收起引用区，复查最小窗可见属性列表、值框和应用按钮。复验静态控件增删、上下移动、两次撤销、保存后重新启动拾取及动态页面拒绝写入。S6 恢复、S7 编辑和属性脚本通过。

```powershell
cmake --build build-s1 --target simple-studio studio-project-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_design_win32.py build-s1/simple-studio.exe
```

## M19 绑定与事件

拆分视图中，选中控件并筛选目标属性，点「绑定」查看可用字段、类型及写入限制。模型字段直接使用 `script.count` 等路径。可写文本可用 `bind(script.draft)`，显式 setter 沿用配置的单文本参数命令。自定义写回需在源码核对。点「事件」可定位已有声明，给 Button 的 Click 或 TextBox 的 EditCompleted 选择参数匹配的命令。已有标准脚本调用可跳到方法。具名按钮没有 Click 时可通过项目工具预览并生成页面和脚本改动，应用后回到工作台按 F5 重读。命令由预览配置描述，任意事件表达式仍通过源码维护。

基于 Studio `1777881` 增加 M19 改动。Windows x64、150% 缩放，开发构建目录中复跑。

```powershell
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
python -B tests/m15_script_acceptance.py
python -B tests/project_events_win32.py build-m6/simple-studio.exe build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe
```

两组通过。静态生成覆盖 Python 和 Lua 的事件、跳转位置和撤销。实际窗口从无事件、固定文本的临时计数器生成字段和 Click，保存后用 Lua 宿主打开，点击前后检查数字区域变化，实看读数 0 变为 1。另实看深浅主题的字段、事件菜单，核对键盘选择、搜索焦点、遮挡与文字裁切，定位到 Lua 第 11 行的 increment。另用 Python 宿主启动迁移后的 ledger，核对两条记录和金额。未执行 X11 脚本。

### 布局吸附与弹性分配

Canvas 拖动时在 5 dp 内吸附同级控件的对应边或中线，Shift 暂停吸附。Grid 移动时按原跨度显示落点，靠近边界时将整个区域限制在有效轨道。行列容器下通过选区属性操作选择弹性权重或按内容布局，多选须在同一父级。

Windows 11、150% 实跑 `python -B tests/snap_win32.py build-m6/simple-studio.exe`。实看两按钮边缘与中心线、跨度为二的网格落点和两项不同权重的预览。三组保存后核对源码，单次撤销恢复原始字节。

### 模板与组件

工具箱和控件树使用相同的 Studio Icons 字形表示控件类型。未收录的项目组件沿用组件图标。在工具箱中输入“模板”筛选双栏表单、操作按钮组与标题卡片。选择后可点添加或从拖入画布按钮放置。项目组件面板按静态索引统计引用数及文件数，支持定位槽声明、仅填必填槽或填充全部槽。投影内容使用正式 content 语法，动态投影内部仍通过源码编辑。

搭配 libsimple 9acce553，Windows 11、150% 实跑 `python -B tests/templates_win32.py build-m6/simple-studio.exe` 及 library_win32.py。检查缩略图、列表文字、实例投影、表单布局、保存和单次撤销。修复多组件文件初始选中未挂载定义及空输入占位表达式。长控件名悬停滚动。
