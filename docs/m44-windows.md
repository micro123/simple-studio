# M44 属性表与工作区

Studio e7a2523 加本次改动，libsimple 570b833d、d207b5d5。Windows 11 x64，MSVC Release，144 DPI。工作台使用同一 PropertyGrid，工作区分别保存控件收藏、属性收藏、折叠分类和名称列比例。

## 使用

- 在紧凑属性表中拖动名称右缘的短柄。拖动期间当前行预览，松开后所有行同步。设计选区中本地声明请求粗体，最终字重取决于已注册字体。属性的本地声明与框架默认值不同是两个概念。
- 点击分类标题切换折叠。设计面板搜索或选择子集时临时展开命中的组，清除筛选后恢复。选区属性命令可收藏当前属性。
- F6 从筛选框进入匹配项。普通数值框用上下键调整草稿，按 Enter 或离开编辑器提交，Esc 取消。来源声明步长和范围时遵循该约束，缺省步长为 1。没有从布局实测尺寸推断任意属性的合法范围。

## 复跑

按 [M43](m43-windows.md) 准备构建树。以下命令从 Studio 根目录运行。使用独立桌面的窗口消息和 PrintWindow，未切换前台。

```powershell
cmake --build build-m6 --target simple-studio studio-design-tests studio-toolbox-tests -j 1
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
python -B tests/isolated_win32.py tests/property_state_win32.py $exe build-m6/m44state
foreach ($suite in 'property_table','project_selection','project_editing','style_transfer','project_views') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" $exe
}
```

## 结果与限制

- Studio CTest 12/12，以上六组离屏用例通过。曾因分隔条抢焦点导致滚动和捕获取消，改为拖动不抢焦点。实看两种主题，拖动时短柄高亮，松开后名称比例从 42% 增至约 52.8%，值列边缘对齐。长名称受列宽限制，视口边缘可见部分行，焦点值与下方说明分离。
- 收藏 FontSize 并折叠本地组，重开后核对工作区状态。搜索 Width 后本地项可见，F6 焦点框清晰。上、上、下三次步进后，深色 160 变为 161，浅色 160.25 变为 161.25。提交前磁盘文件未变，保存后只有宽度字面量改变，一次撤销再保存恢复原始字节。
- 框架的单精度值曾被转换为整数，修正后源码又出现多余的小数尾缀。改为按实际精度生成数字文本。框架 reflection_inspector_source、native_gui_source 和 native_gui_designer_document 通过，core_tests 的 value-interpretation 组 26 例 338 项断言通过。公开声明由 Clang 和 MSVC 检查。并行复制 DLL 曾失败，串行构建通过。
- 本轮未实测全部专用编辑器、连续跨行键盘编辑、共享样式提取和集合编辑。独立桌面不证明前台切换与真实系统悬停。截图、日志和临时副本按 [验证产物](../README.md#验证产物) 清理，复跑生成。
