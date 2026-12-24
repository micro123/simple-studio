# S10 测试管理

一个受信任的 CMake 候选同时指定一个 D7 语义用例和一个 D5 视觉计划。在 [studio_candidate](../cmake/StudioCandidate.cmake) 中将 VISUAL_PLAN 与 BASELINE 成对传入，或者在本机候选 JSON 中指定 `"visual": {"plan":"quality.json","baseline":"baseline"}`。这两个路径可以相对候选文件，test 仍为绝对路径。未指定视觉计划的项目可以单独运行语义测试。

## 用工作台复跑

下面的命令使用构建目录生成的示例候选。在配置好的 Windows 开发终端中运行，首次创建基线时使用新的目录。

```powershell
cmake --build build-s1 --target simple-studio studio-source-target
build-s1/simple-studio.exe --preview examples/quality.json --snapshot build-s1/quality-baseline --snapshot-only
build-s1/simple-studio.exe --project examples/run-project --entry Main.gui --candidate build-s1/studio-source-target-Release.studio.json
```

- 在运行菜单中选择测试结果（Ctrl+F2）。F2 构建并运行磁盘用例，失败时保留步骤、目标、实际值与应用、SDK、资源摘要。Shift+F11 停止候选，结果保留到本次工作台关闭或下一次语义运行。修正后点复跑语义。
- Shift+F2 在独立进程中比较磁盘上的页面和基线。上组和下组循环查看各配置。橙色标记变化像素。无像素变化时显示当前帧，结构和检查点变化单独列出。计划、字体、尺寸或就绪条件不一致时列为待复核。重新比较不会清除语义结果。
- 每次比较在候选构建目录的 `studio-visual-<id>/` 下写入报告、截图与差异图。按结果行的目录名查找原图。重新建立基线须明确指定新目录，不覆盖旧基线。批处理命令退出码只报告采集和写入是否成功，差异和待复核项见 report.json 的 samples。
- 两类证据的进程和输入相互独立。示例中语义测试操作 Mixer，视觉测试使用 quality.gui 的八组预设。截图相同不保证业务行为正确，也不消除页面原有的布局问题。详见 [D5](d5-preview.md) 和 [S4](s4-run.md)。

## Windows 首版验收

基线 Studio `db70ebc` 加本阶段变更、libsimple `3b423e42`，MSVC Release x64，150% 缩放。使用以下命令在可交互桌面复跑。

```powershell
python -B tests/project_results_win32.py build-s1/simple-studio.exe build-s1/studio-source-target-Release.studio.json build-s1/ide
```

深浅主题分别验证首建和拒绝覆盖基线、改色后八组产生像素差异、仅修复第 5 步预期后语义通过、还原颜色后八组一致、改变计划字号后八组待复核。失败断言预期 40、实际 45，定位到 Mixer.gui 的 Gain。结束进程后保留构建身份，原基线逐文件不变。实窗查看默认和最小尺寸，检查运行菜单键盘选择、按钮点击、禁用状态、源码选区、缩略图、长行滚动、对齐与可读性。截图和本地候选不入库。未覆盖跨机字体或其他平台。
