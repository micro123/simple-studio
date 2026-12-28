# Linux 源码联编验收

## 2026-12-28 助手独立工具窗

以 Studio `e79efa2`、libsimple `bce161d0` 加本轮源码修改联编。需安装[工具窗依赖](assistant.md#linux-源码联编)、
Pillow、Xvfb、xdotool、xprop 和 Niri。Niri 仅用于隔离测试。构建后在 Studio 源码根目录执行以下命令。

```sh
ctest --test-dir build -R '^studio_agent_' --output-on-failure
python3 -B tests/assistant_window_linux.py build/simple-studio ../libsimple
```

四项助手测试通过，包含浏览器回退。实窗测试在 X11 读回父级并终止主进程确认助手一并退出。
嵌套 Niri 上，Ctrl+Alt+H 打开同工作区的浮动助手，再次唤起复用原窗，关闭后重建，退出时清理服务标记。
人工检查深色项目中心及浅色 Counter 项目，确认显示 Main.gui、会话区和输入框。
点击建议问题可填入中文草稿，连续 Shift+Enter 与键盘输入会扩展输入区，滚轮可返回首行，底栏和焦点框可见。
两次启动分别验证两个入口，未测试运行中连续切换项目、中文输入法、在线模型、其他桌面或安装版。

## 2026-12-28 联编复验

Studio 基于 `35af9d0`，相邻的 libsimple 基于 `ae067fe8`，包含本轮修复。Arch Linux x86_64、GCC 16.2.1、Ninja、Release。启用 Lua、Python、三个语言服务器和 Wayland 输入驱动，**38 项 CTest 一次复跑全部通过**。

| 场景 | 实际检查 |
| --- | --- |
| 工作台和设计器 | Xvfb 上覆盖 96、192 DPI 与深浅主题。命令面板等筛选结果呈现后再按回车，验证项目查找、快捷打开、事件绑定、共享资源编辑和撤销。更新项目中心及账本按钮命中位置，项目工具与其他 X11 测试共用显示资源锁 |
| 原生 Wayland | 独立 Sway 会话覆盖跨输出缩放、中文组合输入与提交、剪贴板、文件选择和导入。账本确认窗使用 `"modal": "auto"`。在没有原生模态能力的合成器上把焦点切回主窗，点击主题按钮不改变数据库，更新保持在 v5。取消后更新切换到 v6，仍有 4 条记录，再次点击才切换主题 |
| 离屏与联调 | 覆盖 C++、Python 和 Lua 语言服务、脚本模型、实时更新、回归计划、源码与帧诊断。查看深浅主题工作台、命令面板、项目中心、确认与编译错误界面，核对文字、按钮、焦点及操作结果 |

额外用 X11 项目中心生成 Python 与 C++ 混合账本工程，验证两次页面和脚本更新不触发原生重编。引入编译错误后能定位源文件且原进程可用，取消重启、另存草稿并重新编译后，计算结果从 3122 变为 3124。另跑 `tests/agent_review.py` 的本地修改审查。这些补充检查不计入 38 项。

复跑时使用下方的[源码构建命令](#复跑)，并按 [M34 的复跑步骤](m34-wayland.md#复跑)设置 `STUDIO_WAYLAND_INPUT_DRIVER` 和隔离会话依赖。运行 CTest 前将 `STUDIO_CLANGD`、`STUDIO_PYRIGHT`、`STUDIO_LUA_LS` 指向各自的语言服务器。未配置 Wayland 输入驱动时不会注册该桌面用例。

本轮未覆盖 Windows、ARM64、物理多屏、独立 SDK 与安装包或在线模型。应用内模态只约束本应用输入，合成器仍可改变焦点。

## 2026-12-26 基线

2026-12-26，Arch Linux x86_64，GCC 16.2.1，Ninja，Release。基于 Studio `803d608` 和 libsimple `cf698a66`，包含本轮两个仓库的修复。使用相邻的 libsimple 源码，启用 Lua、Python 及测试目标。

> 后续的 [M32 与 M33](m32-m33-linux.md) 将工作台主题、DPI、语言服务和账本纳入 CTest。[M34](m34-wayland.md) 在独立 Sway 会话中补齐原生 Wayland 桌面交互。[M35](m35-live.md) 和 [M36–M38](m36-m38-live.md) 继续覆盖项目中心、模块更新、多窗口与账本草稿。下文记录新增这些用例之前的 27 项基线。

## 结论与范围

Linux CTest 全量通过 27/27。补充脚本热更新用例和符号字体回退后，复跑项目工作台、设计器、脚本联调、工具箱对齐和追踪面板，通过 5/5。X11 交互使用 Xvfb 独立显示器、真实窗口和临时项目副本。Wayland 仅在独立 KWin 虚拟输出中强制使用原生后端，取消 DISPLAY 后打开 selection 工程，核对工作台首帧、Wayland 窗口标题、缓冲区提交与释放。未验证 Wayland 桌面交互、物理显示器、独立 SDK、安装包、Windows 和 ARM64。M25 至 M31 的 Windows 记录仍按各自的实测范围保留。

| 验收项 | 证据 |
| --- | --- |
| 项目与编辑 | F8 定位错误、F9 修改属性、逐字节回读、工作区恢复、预览崩溃恢复、外部冲突、中文路径、大项目索引及构建运行 |
| 画布与属性 | 工作台自身的 Workbench.gui 可切入设计、插入、撤销和预览。260 个子控件的页面可从错误跳到第二页，键盘往返两页，核对源码字节选区和原文件。覆盖多选、样式来源、绑定、事件与共享主题修改 |
| 诊断 | F8 布局、F9 输入、F10 帧导航，录制、源码定位与预览。检查深浅主题的离屏布局和输入面板，帧纹理路径使用软件 OpenGL |
| 脚本与混合应用 | Lua、Python 计数器和 Python 账本通过 96、144、192 DPI 离屏检查。普通宿主验证模型实例隔离和动作，X11 覆盖账本多窗口、异常跳转、工程生成及混合调用 |
| 回归工具 | 运行示例回归计划，注入模型与视觉失败，复查 JUnit、基线保护、恢复和混合性能对照 |

新增 6 个 CTest 项目，复用 3 组离屏、2 组普通宿主和 1 组模型工具测试。其余补充检查不计入 27 项。

- 浅色 192 DPI 下另跑 `editing`、`field_pages`、`selection`、`shell`。独立 Fcitx5、Rime 和会话总线通过中文输入与保存检查。
- 实看深浅主题工作台、命令面板、快速打开、项目中心、画布与属性分组。补充符号字体回退后，展开和收起分别显示向下和向右的三角形。
- 为 C++、Python、Lua 分别显式配置 clangd、Pyright、Lua Language Server。用真实编辑器的 Ctrl+J 补全未保存内容，Ctrl+S 回读，再用 F12 跨文件定位，在目标位置插入字符并比对字节。该项是本轮单独探测，常规测试不依赖外部语言服务。
- 补充的 `hot_reload` 在同一个应用宿主中核对 Lua 和 Python。无授权时拒绝启动，错误脚本保留原动作，修复后计数从 2 加到 7，撤销授权再改文件后仍加到 12。只覆盖单窗口入口脚本和标量状态。

## 本轮修复

- 按 C++ 声明顺序初始化 PropertyGrid、项目中心和工具箱测试的字段，离屏测试显式引入数学头文件。
- 工作台自身的控件与引用数超过 ComboBox 的 256 项上限，打开属性时抛错，设计视图只切换了一部分。Studio 按页提供选项，保留完整索引，按目标位置自动换页。超过上限时每页最多 254 个条目，另留两个翻页位置。
- 更新 X11 自动化中的高级源码工具快捷键、属性编辑和异常跳转位置。计数器回归直接使用配套脚本宿主，移除已过期的模型构造方式。

## 复跑

按 [README 构建说明](../README.md) 准备依赖。X11 检查还需 Xvfb、xdotool、xclip、xrdb、xrandr、ImageMagick 和 Pillow。中文输入检查另需 Fcitx5、Rime 与 dbus-run-session。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSTUDIO_LIBSIMPLE_SOURCE_DIR=../libsimple -DBUILD_TESTING=ON \
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON
cmake --build build --parallel 6
ctest --test-dir build -j3 --output-on-failure

screen="-screen 0 3000x2000x24 -noreset -dpi 192"
for name in editing field_pages; do
  xvfb-run -a -s "$screen" python3 -B tests/project_x11.py \
    build/simple-studio build/studio-source-target-Release.studio.json \
    --light --dpi 192 --case "$name"
done
for name in selection shell; do
  xvfb-run -a -s "$screen" python3 -B tests/designer_x11.py \
    "$PWD/build/simple-studio" --light --dpi 192 --case "$name"
done
xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96" python3 -B tests/project_x11.py \
  build/simple-studio build/studio-source-target-Release.studio.json --case ime
```

离屏测试输出位于 `build/offscreen/`。核对后按[验证产物说明](../README.md#验证产物)清理本轮生成的文件。
