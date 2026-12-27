# M41 控件树与安装版回归

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

基线为 Studio 405cb8a 加本次改动、libsimple d37b4360 工作区，Windows 11 x64，MSVC Release。框架工作区另有并行改动，本阶段只使用已公开的 ListBox 行工厂、Icon、TextBlock、ToolTip、CommandPalette 和工作区状态接口。没有修改第三方代码。

## 使用与复跑

拆分和设计视图的控件树使用独立的展开箭头、图标、名称与类型。单击箭头或用左右键折叠、展开，叶节点按左键跳到父级，已展开分支按右键选首个子项。上下键按可见行移动，源码与画布选区会展开祖先并滚入可视区域。悬停长名称可查看完整内容。工作区按文档内容摘要恢复树的折叠状态。匿名同类节点用同级次序标识，重排后折叠位置可能变化。

从已配置的构建树安装至新目录，在交互式桌面逐项运行。直接运行控件树测试会短暂移动鼠标并恢复原位置。通过[独立桌面入口](m43-windows.md)复跑时跳过系统指针悬停，保留其余键盘与选区检查。日志、画面与重建目录保留在本地构建树。

```powershell
cmake --build build-m6 --target simple-studio studio-toolbox-tests
ctest --test-dir build-m6 --output-on-failure
cmake --install build-m6 --prefix build-m6/m41-install
$exe = 'build-m6/m41-install/bin/simple-studio.exe'
python -B tests/project_structure_win32.py $exe build-m6/m41-tree
python -B tests/project_resources_win32.py $exe -
python -B tests/self_host_win32.py $exe build-m6/m41-self
foreach ($test in 'project_editing','commands','typography','project_selection','property_table','project_views','gesture','project_theme') {
    python -B "tests/$($test)_win32.py" $exe
}
```

## 实测

- CTest 12/12。单独测控件树六行，在深浅主题及 100%、125%、150%、175%、200% 五档离屏渲染中，计算非透明图标与文字上下界中点。60 组最大绝对差为 1 个物理像素。工具箱原有样本仍通过。
- 物理桌面为 3840 × 2160、144 DPI。实看深浅主题的标题、菜单、工具栏、活动栏、项目与控件列表、属性表、标签、状态栏、命令筛选和下拉层。图标与文字同排，层级和选中底色清晰，长名列保留类型位置，悬停层能读到完整名称及类型，移开后关闭。折叠按钮子树后向下选到 Phase，重新展开后可选子文本。退出重开工作区，折叠位置与选区对应正确。第一次测试等待的恢复提示被属性状态覆盖，改为核对恢复文件、重开后的选中节点，双主题复跑通过。
- 安装版三项回归通过。布尔选项按紧凑列表实际位置命中，译文检索核对输入字节数及可选项再回车，验证中文更新、英文不变及缺失资源。自编辑等到输入、撤销和重做各自的光标位置，保存后逐字节比对，重新构建工作台资源并启动检查背景。
- 扩展实窗用例通过。首次布局命令在弹层刚显示时未收到查询，误选前次候选。给原生输入留出激活时间，再等完整查询，深浅主题重跑通过。另检查属性表的编辑、取消、焦点切换和空值，复核主题菜单、按下与聚焦画面、字体、图片、图标、布局拖动、复制、撤销和保存。
- 其他物理缩放比例未测。现有状态画面只覆盖上述组合，尚未对所有控件逐个核验八种状态和右键菜单。全新 Windows 与远端执行情况见 [S30](s30-windows.md)。

## 主窗口圆角

在 Studio 17dc632 上增加 Windows 主窗口系统标准圆角。欢迎页与项目工作台共用主窗口，独立检查器与预览不变。创建后通过 PlatformWindow::set_corner_preference 请求 Round，系统报告 Unsupported 时沿用默认外观。没有更改客户区、控件布局和窗口命中测试。

在启用桌面合成和系统圆角的 Windows 11 桌面运行，需能完整容纳还原后的工作台，测试会短暂置顶并截图。

```powershell
python -B tests/window_corners_win32.py build-m6/simple-studio.exe build-m6/corners
```

150% 桌面实看深浅主题各三张合成画面。普通与还原尺寸均为 1620 × 1110，四角均呈圆弧，状态栏底色与外框贴合。最大化时可见工作区为 3840 × 2088，四角贴边。标题图标、关闭按钮和底部编码文字完整。脚本同时核对系统偏好、最大化状态、原位还原及四角背景色，六组均通过。未实测不支持圆角的系统。

## M41.1 控件树自动展开与只读状态

Studio 952582a 加本节改动，libsimple f359a83f，Windows 11 x64、MSVC Release、144 DPI。使用独立桌面上的真实应用窗口，鼠标和键盘消息由测试发送。长名称真实悬停沿用上节交互桌面实测。

```powershell
cmake --build build-m6 --target simple-studio
foreach ($name in 'project_structure','tree_reveal','structure_commands') {
    python -B tests/isolated_win32.py "tests/${name}_win32.py" build-m6/simple-studio.exe "build-m6/p1/final-$name"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
```

- 深浅主题分别打开包含组件实例和条件分支的 16 行页面。核对箭头、图标、名称、类型、实例与动态只读标记，按 Delete 拒绝删除动态分支。折叠 Group 后剩五行。从画布点选 Target 后自动展开并滚至末行。实看蓝色焦点框、树中最后一行、画布边缘与源码高亮。上下键可在 Item9 和 Target 间移动。
- 首次自动展开后状态栏仍显示五行。本次在自动展开时更新行数并安排工作区保存，复测显示 16 行，重跑折叠恢复和结构命令通过。初版测试将 Canvas.X 当作组件输入，挂载失败，改用普通面板承载组件。
- 提取 Heading 后在项目树打开未保存的 NewPart.gui，控件树显示只读，结构命令禁用，Delete 收到只读提示。放弃草稿退出，原始页面字节不变，磁盘未创建新组件。属性表仍显示英文只读说明，留在 M41.2 处理。工作台 CTest 12/12。

## M41.2 与 M41.3 属性表复验

在 [连续键盘编辑测试](m44-windows.md) 同一构建上重跑 tree_reveal。深浅主题截图中未保存组件的属性行已显示“请先保存新组件”，底部为“FontSize · 只读”，重置和应用禁用。筛选、焦点、输入错误和修正的行位置保持一致。未将此结果外推到其余工作台控件。

## M41.2、M41.3 工作台状态验收

Studio `c334044` 加本次修订，联编 libsimple `0f5554e3` 工作区。Windows 11 x64，MSVC Release，144 DPI。工作台沿用 Tool 和 Primary 两组样式。原先十二个按钮未声明按下样式，深色主题下设计按钮为灰色。补齐视图、间距、属性和引用按钮的按下与禁用反馈。控件树右键菜单的五项按键原先拼在标题里，改用 MenuItem::set_shortcut_hint，与文件菜单共用右对齐提示列。直接声明 Shortcut 会注册按键且拒绝单独 Delete，树仍沿用原有键盘处理。

在交互桌面运行第一项时会短暂移动指针并恢复。其余测试用独立桌面消息和 PrintWindow，独立桌面不验证系统指针悬停。先在配套框架测试树构建 native_gui_control_tests 并配置运行库路径。

```powershell
ctest --test-dir $env:LAB_BUILD -R '^native_gui_controls$' --output-on-failure
cmake --build build-m6 --target simple-studio
$out = 'build-m6/m41check'
python -B tests/workbench_states_win32.py build-m6/simple-studio.exe "$out/pointer"
cmake --install build-m6 --prefix "$out/install"
$exe = "$out/install/bin/simple-studio.exe"
foreach ($name in 'workbench_states','structure_commands','property_keys','tree_reveal') {
    python -B tests/isolated_win32.py "tests/${name}_win32.py" $exe "$out/i-$name"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
python -B tests/isolated_win32.py tests/project_views_win32.py $exe
python -B tests/isolated_win32.py tests/commands_win32.py $exe
ctest --test-dir build-m6 --output-on-failure
```

| 区域 | 深浅主题实窗结果 |
| --- | --- |
| 标题栏、工具栏、活动栏、状态栏 | 实看应用图标、标题、预览和系统按钮，禁用的停止、保存和撤销文字较弱。设计按钮经系统指针悬停、按下、选中后分别取样。深色为 #313a4c、#354969、#273f60，浅色为 #e2e9f6、#cedefb、#ddeafb。按下区高 42 物理像素，相邻命令未移位。设计与侧栏联动。底部状态、文档类型、行列及编码清楚。 |
| 菜单、上下文菜单 | 方向键在文件菜单跳过禁用的保存，控件树菜单移动到剪切。两者单行焦点变化区均为 42 物理像素，边界未挤压标题或快捷键。Escape 关闭后底层可操作，鼠标执行包裹、撤销、保存和重开通过。 |
| 工具箱、下拉层 | 实看展开和收起、勾号及文字，按钮类三行图标、标记与文本中心差不超过一个物理像素。浮层覆盖下方控件，关闭后画布可选。 |
| 项目树、控件树、标签 | 两份 GUI 切换后活动标签、项目选区、源码与画布对应。自动展开滚至末行，键盘焦点框清晰。未保存组件树行只读，禁用项与可编辑项可区分。 |
| 属性表 | 筛选后聚焦、输入非法尺寸、错误原位提示、修正、连续编辑、撤销均通过。编辑与错误两帧的分类及相邻行名区域逐像素相同，错误未遮住输入或推移下一行。 |

首次直接将鼠标放在按钮上时浅色主题没有产生悬停变化。改为先移至空白，再进入按钮并核对系统命中和指针位置，两种主题通过。六组安装版实窗、Studio CTest 12/12、框架控件测试 310 例通过。八种状态按适用控件检查，物理缩放仅 150%，其余缩放的离屏范围沿用上节。

## M41.4 最终安装版复核

Studio e6f5692，libsimple 17d9ef52。Windows 11 x64、MSVC Release、144 DPI。使用 [M44 安装版](m44-windows.md)重新核对属性、译文和自编辑，并复跑控件树。

```powershell
ctest --test-dir build-m6 -R '^studio_toolbox_alignment$' -V
$out = 'build-m6/m44check'
python -B tests/isolated_win32.py tests/tree_reveal_win32.py "$out/install/bin/simple-studio.exe" "$out/tree-final"
```

| 检查 | 结果 |
| --- | --- |
| 深浅主题离屏普通行 | 每种主题 6 行 × 5 档。100%、125%、150%、175%、200% 各档最大绝对偏差依次为 0.5、1、1、0.5、0.5 个物理像素。 |
| 独立桌面实窗特殊字形 | 150% 下人工复核展开三角、层叠面板、组件立方体、按钮指针和文本图标。按钮指针下沿略低，未碰到下一行。实例、动态只读、只读标记可辨。末行 Target 自动滚入视口，右侧滚动条与焦点框相接，未遮住名称和类型。 |
| 交互桌面 | 物理缩放、悬停和指针结果见前文。此次独立桌面复验未新增物理缩放档位。 |
