# M43 控件树命令与离屏复验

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
