# S7 编辑与属性

## 从错误到修复

在项目中打开 `examples/editing/Main.gui`。把 `FontSize` 的值改为 `"large"`，按 F8 选中问题值。F9 展开属性查看 `f32` 类型，Enter 聚焦值框，输入 `24`，点击应用到草稿。选中 `Wrap` 后用布尔下拉框切换。修改仍走同一份文档的撤销、重做和 Ctrl+S 保存流程。

在属性名中间或末尾按 Ctrl+J，或选择文件菜单的「源码补全」。面板按当前前缀列出优先匹配的可写属性、控件和项目组件，可继续输入筛选。方向键选择，Enter 替换完整标识符，Escape 关闭。明确选择文本时只替换选区。版本变化拒绝旧候选。字符串和注释内部不补全。

## 实现与限制

通过 `UiSourceBuffer::tokens` 取得词法范围，`describe_ui_control` 和 `ui_control_names` 提供正式工厂及属性，`CommandPalette` 负责筛选和导航。语法不完整时没有当前节点快照，仍可补全已知控件及其他文件组件。静态唯一字面量用 `read_literal` 诊断，问题进入大纲并标红。动态节点、未知属性、宿主注册和绑定表达式仍依赖实际挂载，静态检查不能保证整个页面可运行。

布尔字面量使用 `ComboBox`，其他属性显示反射类型并保留表达式输入，沿用正式值转换和写入。需要把布尔常量改成绑定时直接编辑源码。

## Windows 验收

基线为 Studio `c5f5592`、libsimple `3b423e42`。在 x64 MSVC Release、150% 缩放和深浅主题实窗复核。确认菜单与补全浮层、候选高亮、键盘焦点、布尔选项和中文文字可见，退出浮层后可以继续编辑。测试在临时项目制造类型错误，核对 F8 的原始字节选区、纠正后计数清零、布尔值变更、两次撤销及保存后逐字节一致。另测在标识符中间补全、注释跳过、过期版本和相邻表达式保留。原属性编辑、播放器两页独立预览通过。

```powershell
cmake --build build-s1 --target simple-studio studio-project-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_editing_win32.py build-s1/simple-studio.exe
python -B tests/project_properties_win32.py build-s1/simple-studio.exe $env:STUDIO_I18N
```
