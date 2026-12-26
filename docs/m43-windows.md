# M43 设计器实窗与离屏复验

基线为 Studio 42c3e5b 加本次改动及 libsimple 750773c6，Windows 11 x64、144 DPI、MSVC Release。框架工作区另有并行图表与文件选择器修改。控件树复用 ListBox 多选和 ContextMenu。复制、插入、移动、重排、包裹、解包和删除复用 UiSourceBuffer 命令。原有 rename_component 只修改组件定义，新增 rename_node 按声明名和引用范围更新同一组件内的静态控件。

## 操作

- 普通点击替换选区，Ctrl 点击切换单项，Shift 连选。拖至可见行顶部或底部调整前后次序，中间区域移入容器。状态栏显示目标。多选按源码顺序移动，父子重叠时只移动祖先。拖到自身、后代或不接受子项的控件会显示原因。
- F2 命名或重命名一个控件，Enter 提交，Esc 取消。冲突保留输入并在框下说明。字符串、注释和其他组件保持原样，不更新外部脚本。动态作用域中的引用需要人工处理。
- 右键选择工具箱插入、面板包裹、解包、上下移动、转到定义或删除。Ctrl+X 剪切，Ctrl+C 复制，Ctrl+V 粘贴到选定容器。剪贴内容只在当前工作台内使用。解包会移除容器本身的属性。先在私有候选完成所有变更，再写回一笔编辑历史。

## 复跑

使用已配置的构建树。独立桌面运行器使用 pywin32 新建不切换的桌面，创建正常 Studio 窗口，按消息驱动操作，以 PrintWindow 取客户区画面。修饰键仅设置在测试与目标窗口共享的输入队列。只在支持消息输入的用例中使用。原生指针悬停、前台切换、任务栏和桌面合成不由此证明。

```powershell
cmake --build build-m6 --target simple-studio studio-design-tests studio-toolbox-tests
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
python -B tests/isolated_win32.py tests/project_structure_win32.py $exe build-m6/m43fold
python -B tests/isolated_win32.py tests/structure_commands_win32.py $exe build-m6/m43tree
foreach ($test in 'gesture', 'project_selection', 'project_views', 'property_table', 'commands', 'typography') {
    python -B tests/isolated_win32.py "tests/$($test)_win32.py" $exe
}
```

## 结果

- libsimple 的 native_gui_source 通过 34 个用例。Clang 语法检查与 MSVC 构建通过，均有既有 i18n 声明警告。Studio CTest 12/12。模型测试覆盖匿名项、跨父级前后移动、祖先与后代重叠、循环放置。
- 独立桌面深浅主题通过折叠、键盘与恢复。首次发现 Num Lock 使上下键只移动焦点框，修正后选区随焦点移动。独立桌面不移动系统指针，长名悬停沿用 [M41](m41-windows.md) 实窗记录。
- 深浅主题实看右键菜单、改名冲突、面板包裹、多选前后及重开画面。选中底色和主项焦点框可区分，画布两项同步高亮，重名提示与正文不重叠。改名后逐字节比对，注释未变。拒绝将面板拖入后代，解包、剪切、粘贴、撤销、重做、保存和重开通过。跨容器移动由模型测试覆盖，独立桌面验证了多选排序。未覆盖拖出可见范围自动滚动、所有组件实例导航和从空白页搭建整页。

## Grid 轨道和多选尺寸

Studio a58bf73 加本次改动，框架和桌面条件同上。选中 Grid 后，拖动相邻行或列之间的边界，画布显示分隔线与两侧 dp，释放后按这次实际尺寸写入两个固定轨道。Ctrl+Alt+A 打开选区属性操作，搜索“追加行”“追加列”或“第 1 列 自动”等。固定采用当前实测值，比例设为一份。删除轨道时，后方子项向前移动，跨越该轨的跨度缩短。单独占用该轨的子项需先移走，自动放置或动态位置需先明确归属。至少保留一条轨道。

选择显式指定位置的子项可向右或向下增大跨度，拆分恢复为一行一列。此处仅修改选中控件的跨度，不合并控件内容，相邻已有控件可能重叠。多选时可按主选项实测值统一宽度、高度或两者，仍受父布局和子项尺寸约束。框架提供的 PreviewLayout 给出实际轨道位置和比例，单位转换使用已注册的 GridTrack 文本转换，关联子项与轨道声明通过 set_node_literals 一次提交。

```powershell
python -B tests/isolated_win32.py tests/grid_designer_win32.py build-m6/simple-studio.exe build-m6/m43grid
```

- 深浅主题离屏分别拖动列至 170、182 dp，行至 92、80 dp，逐字节核对注释和其余文本，撤销、重做和保存通过。新增第三列再删除，原文恢复；拒绝删除独占第一列。第一列切换 Auto、比例、固定通过。首次检查发现附加属性名称影响命令可见性，改由父布局决定入口，依旧经源码命令校验。重新验证向右合并、拆分、两项 182 × 80 dp 写入与撤销通过。
- 实看分隔线、尺寸反馈、命令列表、跨度变化和多选框。统一尺寸写入后，第一列只有 170 dp 可用宽度，画布按父布局裁切。没有把相等的源码声明计为相等的实际绘制尺寸。CTest 12/12，复跑控件树和设计视图通过。尚未验证全部行操作、向下合并与最小最大尺寸组合。

## M42 文档画布恢复与 M43 多选排列

以 Studio 87ed6e9 和 libsimple 9535ab85 工作区为基线，Windows 11 x64、MSVC Release、144 DPI。工作区按文档摘要保存设计画布的缩放和滚动位置。进入设计时等当前页面完成布局再恢复，未保存过的文档从 100% 开始。重开仍先进入源码，恢复主选项，不保存临时多选集合。

在画布按 Alt 拖动框选，或在控件树按 Shift 连选。按 2 缩放到整个选区，按 0 恢复 100%。同一 Canvas 的静态子项在选区属性中可按主项左、中、右或上、中、下对齐。三个以上可按位置水平或垂直等距分布，保持首尾不动。按预览实测边框计算位移，保留外边距。空间不足、负坐标和表达式冲突会拒绝写入。沿用 PreviewLayout、诊断快照和 set_node_literals，整批修改一次撤销。

```powershell
cmake --build build-m6 --target simple-studio studio-design-tests
ctest --test-dir build-m6 -R studio_design_commands --output-on-failure
python -B tests/isolated_win32.py tests/canvas_arrange_win32.py build-m6/simple-studio.exe build-m6/p1/canvas_arrange
```

- 模型验证小数、外边距、右对齐、垂直居中、间距不足和表达式保护。初次实窗在命令弹层关闭时读取布局失败，调整为打开面板时取得同帧几何。两种主题框选三个控件，水平等距后中项 X 从 200 变为 250，顶端对齐后 Y 都为 80，逐字节核对原文、注释、撤销、重做、保存及重开。
- 实看选框边缘、三项高亮、主项键盘焦点和缩放后边界。选区放大至约 170%，重开后水平偏移约 153.52 dp，主选项和滚动位置一致。复跑单项缩放时首次出现多选，单独复跑通过。尚未逐项实测全部方向、源码折叠和跨文件不同尺寸画布。

## M43.3 行列与子项约束补测

Studio e3b0a72，libsimple f359a83f，Windows 11 x64、MSVC Release、144 DPI。使用同批构建的安装版及运行库，在独立桌面测试。没有变更系统缩放。执行前按 S30 准备开发环境。

```powershell
cmake --build build-m6 --target simple-studio
& "$env:STUDIO_PYTHON_HOME/python.exe" -B tools/portable.py build-m6 build-m6/p1/delivery-grid/Studio build-m6/modules
$exe = 'build-m6/p1/delivery-grid/Studio/bin/simple-studio.exe'
python -B tests/isolated_win32.py tests/grid_designer_win32.py $exe build-m6/p1/grid-installed
```

- 扩展选区命令后，“第 3 列 删除”曾同时匹配第一、二列的内部命令序号，误选第一列。因为仍有独占子项而拒绝删除。框架改为查找可见标题和说明，空标题仍按显示的编号查找。复拍只有第三列被选中，执行后原文与追加前一致。框架命令面板 31 项断言及三组 CTest 通过。
- 深浅主题实窗分别拖动行列，追加及删除第三行和第三列，拒绝删除有独占子项的第二行及第一列。第一行和第一列均切换 Auto、比例和固定再恢复。向右再向下扩大跨度到两行两列，右下角原控件仍在上层。拆分后行列跨度均为 1。实看颜色、选择边缘、手柄与命令焦点。
- 多选改尺寸后撤销，重开工作区，筛选并点击属性表编辑第一项的 MinWidth、MaxWidth、MinHeight、MaxHeight。实际宽高从 170 × 92 变为 125 × 66 dp，状态栏分别显示 90–125 和 40–66。实看选框和文本，保存保留注释。撤销最大高度恢复 125 × 92，重做重新保存后原文字节一致。
- 独立桌面快速连续用 F6 切换时，曾有焦点仍留在筛选框的情况。正式用例通过鼠标点入行内编辑器，连续键盘编辑仍在 M44.1 跟踪。尺寸约束为 Grid 子项的边框盒限制。GridTrack 本身只有单位与数值，没有轨道上下限，此项继续保留。

## M43.2 画布锁定和隐藏

Studio 3f9fe2c 加本次改动，libsimple 1e172110，Windows 11 x64、MSVC Release、144 DPI。选中已挂载的静态控件，在“选区属性”里用“锁定画布选区”或“隐藏画布选区”。锁定保留图像，隐藏保留布局占位。两者均排除直接画布点选、拖动和框选，作用到子树。仍能在控件树选中该项，编辑源码和属性，或用同一入口解锁、显示。“恢复全部画布交互”清空当前文档的设置。设计时标记不写入源码，不进入源码撤销栈。

工作区按文档摘要恢复标记，键为组件和层级路径。改名、移动或重排匿名同类节点时，路径可能失效或指向新的同位置节点。此前的控件树折叠键不含组件名，需要重新折叠。未验证动态生成实例和跨文件组件内部的独立屏蔽。

```powershell
foreach ($suite in 'canvas_visibility','canvas_arrange','structure_commands','tree_reveal') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" build-m6/simple-studio.exe "build-m6/p1/$suite"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
```

- 深浅主题分别锁定蓝色 A，选中绿色 B 后点 A，选区仍在 B。隐藏 B，实看控件树标记、焦点、画布颜色、选择边缘和手柄。重开后蓝色保持，绿色位置与周围底色一致，框选三个区域只选中 C。恢复全部后重新点选 A，B 的颜色与原声明一致。工作区两项集合均清空，页面逐字节不变。
- 首次以根节点选中时的叠加色作比对，导致锁定后的原始蓝色被判错。改为直接校验未高亮时的声明颜色。另复跑多选排列、控件树、结构命令和 CTest 12/12。

## M43.1 组件定义、实例与跨容器移动

Studio 0bf38b4 加本次改动，libsimple 1e172110，Windows 11 x64、MSVC Release、144 DPI。用控件树右键“转到定义”进入组件，编辑的内容作用于全部引用。工具栏“返回”恢复调用点。在组件定义内部或选中实例时右键“查看组件实例”，可按实例名、文件、行号和所属组件搜索。列表由已有项目符号的目标位置建立，未解析和歧义引用不参与跳转。动态生成的同一调用按源码声明列一次。

```powershell
foreach ($suite in 'component_navigation','structure_commands') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" build-m6/simple-studio.exe "build-m6/p1/$suite"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
foreach ($suite in 'library','templates') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" build-m6/simple-studio.exe
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
```

- 独立桌面上深浅主题都从 First 进入 Action，按下键进入子按钮，F2 改名 Confirm 并保存。实看树节点焦点、两个引用的画布高亮、源码选区与菜单末行。返回 First，再打开定义，在两处实例中搜索 Second，回车跳到第 5 行第二个实例，返回仍在定义。逐字节核对定义只改声明名、调用页未改。
- 结构命令补测拖动 Counter 进入新包裹的 Panel1，检查子树缩进、焦点与保存顺序。撤销后解包，右键从工具箱插入按钮，Delete 删除；单独复制 Total 后粘贴生成新名字，撤销。复跑剪切粘贴、多选重排、非法后代放置、冲突提示和重开。新增末行滚入树可见范围，拆分视图画布仍需向下滚动才能看到末尾控件。另复跑模板和控件库插入。未验证拖出可视区域自动滚动。

## M43.4 从空白页面搭建工作区

Studio e5bd114 加本节改动，libsimple f123ce2e，Windows 11 x64、144 DPI、MSVC Release。基于公开控件目录和 UiSourceTemplate 增加可分开使用的布局和控件模板。每次插入仍走已有 place_node 和 insert_template，成功后才提交给文档。

```powershell
cmake --build build-m6 --target all -j 1
ctest --test-dir build-m6 --output-on-failure
python -B tests/isolated_win32.py tests/blank_page_win32.py build-m6/simple-studio.exe build-m6/p1/blank_page
python -B tests/isolated_win32.py tests/project_views_win32.py build-m6/simple-studio.exe
```

- 深浅主题分别从只含一个空 Panel 和两处注释的页面开始。在控件库插入“侧栏布局”，点树中 Panel2 添加“数据工具栏”。每次用“父级”回到内容列，依次插入“数据表格”“双栏表单”“页尾状态”。共 19 个声明节点。在画布点侧栏标题，转拆分视图，筛选 FontSize，用 F6 修改字号 18 到 20。没有粘贴整页代码。保存、撤销和重做末次插入，逐字节核对注释、属性修改和重开后的页面。
- 实看两种主题的工具箱与树选择、画布、表头分隔、输入框、状态栏、标题与操作按钮、拆分源码和属性焦点。三列表格尚无业务数据，表身留空。工作区模板按 640 × 360 dp 初始画布设计，宽度分配给固定侧栏及弹性内容，未实测更窄布局或真实业务动作。
- 首次更新控件目录后，集合控件排进通用布局分类，Button 选中标记退出下拉首屏。将集合单列，复验三行图标、勾号及文字对齐、切换视图、缩放、拖动尺寸和间距。首次自动输入有时保留 Ctrl 修饰键，脚本退出修饰键作用域时显式恢复原键值，复验通过。

## M43.2、M43.3 画布间距与轨道约束

Studio 1bd1144 加本节改动，libsimple 5cc2fd90。Windows 11 x64，144 DPI，MSVC Release。沿用上文独立桌面，实看 PrintWindow 窗口图。框架按 GridTrack 处理上下限，Studio 沿用正式属性转换、PreviewLayout 和源码事务。

```powershell
cmake --build build-m6 --target all
ctest --test-dir build-m6 --output-on-failure
foreach ($suite in 'snap','gesture') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" build-m6/simple-studio.exe
}
python -B tests/isolated_win32.py tests/grid_designer_win32.py build-m6/simple-studio.exe build-m6/m43check/grid
```

- 深色画布检查吸附、占位线、容器轮廓、树焦点和底栏。浅色 Sheet 的 Padding 为 6、子项 Margin 为 4、Gap 为 12。拖动 A 到 B 上方，显示相邻 16，松开后 A 保持占位框位置，Canvas.X 写入 196，撤销原文恢复。修正了误把包含外距的边框位置写回槽位的问题。相邻值取正交方向有投影的最近同级边框到占位框的间隙，单位 dp。四边不同时依次显示左、上、右、下。工具箱尚未创建的控件外距显示横线。未测极长名称和四边长小数同时出现。
- 深浅主题均从筛选进入 ColumnSpec，输入 `140[100:155],1*[180:]`，按 Enter。实看插入光标、选区、行列分界和尺寸提示。拖向 170 时限制为 155 / 197 dp，保存两侧约束不丢失，切到 Auto 后仍保留，连续撤销三次逐字节恢复。RowSpec 使用相同语法。重跑行列拖动、单位、增删、独占子项拒绝、双向跨度、拆分和子项尺寸。未测隐式行转显式行，需先声明才可拖动。
- 框架 native_gui_controls、native_gui_runtime_ui 通过，Clang 公开头语法检查和 MSVC 编译通过。编译仍有既有 DLL 链接声明警告。上述实窗结果不覆盖物理鼠标捕获或其他 DPI。
