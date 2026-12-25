# M7 检查器诊断面板与 Windows 验收

本阶段覆盖[路线图第 7.3 节](simple-studio-roadmap.md#73-检查器诊断面板)的 F8 布局追踪、F9 输入追踪和公共交互，并复验 F10 帧分析。使用 Studio `953e690` 后的工作树、libsimple `eb0ab071` 和同次源码联编的 D2、D3、帧分析目标。测试环境为 Windows x64、MSVC Release、NativeGui 软件渲染。

## 在检查器中操作

检查器连接已授权的目标后，从控件树或拾取选中控件。以下快捷键属于检查器窗口。项目编辑器原有快捷键保持不变。

| 操作 | 结果 |
| --- | --- |
| F8 | 等待目标下一次自然布局。调整目标大小或滚动内容。等待时再按一次取消 |
| F9 | 开始或停止采集目标窗口的输入交付。当前选中控件用于对照 |
| F10 | 开始或停止帧采集，进入帧时间轴 |
| 点击记录、上一项、下一项 | 选中对应记录。每页最多五行，跨页后更新列表和详情 |
| ← / → | 焦点在追踪详情中时，逐项查看上一条或下一条 |
| Alt+← / Alt+→ | 切换当前追踪项或帧。F6 在树和详情之间切换焦点 |
| Page Up / Page Down | 滚动查看详情及下方的采集前快照 |
| F5 | 重读快照并退出之前的追踪结果 |

### F8 判断文字为什么被截断

先看各段可用宽度和排版宽度。两根条共用刻度，超宽和字形裁剪分别判断。段号沿用绘制顺序，记录中不包含正文。控件可能只显示一部分，但该段文字仍全部可见。

列表保留真实调用顺序，包括同一控件的重复测量。测量行右侧是含外距的返回尺寸，排列行是控件边界尺寸。默认定位到选中节点最后一次排列。详情显示最近一次测量序号、父级和可见宽度。叠加图使用统一的客户区 dp 坐标，依次绘制传入裁剪、父级槽位、控件边界和最终裁剪。图下按相同颜色列出左上角坐标与宽高，重合时可直接比较数值。

### F9 判断输入交给了谁

操作优先，同类路由从新到旧。组首显示路由号和事件，后续行用缩进箭头标出交付序号。列表可浏览本次快照保留的全部交付，详细日志最多展开 32 组。长控件名在选中项详情里换行。快照外的浮层或已移除节点只显示可核对的编号。

消费与拦截分别依据实际交付标志。焦点和捕获是进入交付时的状态，变化箭头对照采集顺序中的前一条记录。锚点所属浮层只在记录提供该关系时展示。布局裁剪和绘制裁剪独立列出，缺失的绘制数据保持未知。命中点处于绘制范围之外不能单独证明遮挡原因。

## 复跑

沿用 [Windows 源码联编配置](m6-windows.md#准备)，开启 `BUILD_TESTING`。实窗脚本需要交互式桌面和装有 pywin32、Pillow 的 Python。关闭其他同名测试目标，在仓库根目录执行。

```powershell
cmake --build build-m6 --target simple-studio studio-project-tests studio-design-tests studio-layout-tests studio-trace-panel-tests studio-layout-target studio-input-target studio-frame-target
ctest --test-dir build-m6 --output-on-failure
$env:PYTHONUTF8 = '1'
python -B tests/traces_win32.py build-m6 build-m6/m7-traces
python -B tests/frame_win32.py build-m6/simple-studio.exe build-m6/studio-frame-target.exe build-m6/m7-frames
New-Item -ItemType Directory -Force build-m6/m7-scales
./build-m6/studio-trace-panel-tests.exe build-m6/m7-scales
```

不传图像目录时，离屏测试只做内存比较。以上目录由复跑生成，不随源码分发。手动核对可分别启动 `studio-layout-target --pick` 与 `simple-studio -v -a studio.layout`，或 `studio-input-target` 与 `simple-studio -v -a studio.input`。

## 验收结果

Studio CTest 4/4 通过。下表为 [Windows 实窗回归](../tests/traces_win32.py) 的观察结果，原始记录来自目标实际提交的帧和交付。

| 场景 | 结果 |
| --- | --- |
| A3 滚动前后 | 边界宽 144 dp，可见宽从 112 恢复到 144 dp。可用宽 116 dp，文字宽保持 41.3333 dp，未报告字形裁剪 |
| A4 长标签 | 可用宽 116 dp，文字宽 248.667 dp，超宽和字形裁剪同时出现。完整边界宽 144 dp |
| 自绘两段文字 | 仅第二段超宽。详细日志未出现样例私有正文 |
| 选择与失效 | 实测第 9 项退到第 8 项，鼠标选择第 6 项，再跨页到第 5 项并返回。等待时取消、目标重建导致失效、刷新、空记录分别显示 |
| Save 和浮层 | 第一次点击由浮层接收，Save 计数未增加。关闭浮层后同位置点击使 Save 增加一次 |
| 嵌套变换 | 实际触发内层按钮，可对照窗口与局部坐标、锚点所属浮层、布局和绘制裁剪。明确提示命中点在绘制区域外 |
| 连续滚轮 | 第一格由 Gain 消费并到达 100。第二格由 Gain 交给 Levels，滚动位置从 64 变为 32 dp。列表共两组、三次交付 |
| 记录溢出 | 560 次交付保留最新 512 次，显示丢失 48 次。截断路径与未采到的绘制裁剪另有离屏样例 |
| 模式切换 | F8 两段文字、F9 空记录、F10 帧分析、F8 重新采集及 F5 刷新连续执行，旧选区不再显示 |

**UI/UX**　144 DPI 实窗分别检查深浅主题、1060 × 810 和最小 850 × 550 dp 窗口、按钮命中、方向键跨页、滚动、状态变化和快照分区。复验了导航按钮文字居中和选中行前景背景同步切换。[F10 实窗测试](../tests/frame_win32.py)重新核对时间轴、前后帧和最慢帧、提交前输入、历史覆盖与外部采集会话。软件、最慢徽标均保持单行。

[离屏测试](../tests/trace_panel_tests.cpp)使用公开的 OffscreenSurface、同一面板和固定诊断记录，在 370 dp 窄栏分别渲染 96、192 DPI 深浅主题。检查长名称换行、单位列、拦截与截断提示，验证选择往返、鼠标命中和键盘切换后的详情像素。96 和 192 DPI 为离屏渲染比例，未在两种物理显示器缩放下复测原生窗口。本轮未运行 Linux、独立 SDK 或安装包验收。
