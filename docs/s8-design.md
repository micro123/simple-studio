# S8 静态设计画布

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
