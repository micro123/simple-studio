# M5 运行时诊断和回归测试

2026-12-25 在 Linux x86-64 上用 Studio `6cf21e2` 和 libsimple `a75097e3` 之后的工作树联编。检查器、目标程序、宿主和语言插件使用同一份框架源码。帧记录格式与 `UiContext` 布局已变化，更新后需一起重建。

## 构建与复跑

沿用 [M4 源码构建](m4-validation.md)，另需 Lua 命令行、ImageMagick 的 `import` 和支持 OpenGL 的 Xvfb。以下命令在 Studio 根目录运行。其他构建目录需设置 `STUDIO_BUILD`。检查器和测试计划会启动程序，仅运行可信项目。测试截图需要独立显示器。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
```

本次 19 项 CTest 全部通过。`studio_frame_navigation` 和 `studio_frame_textures` 验证实际窗口的帧时间轴与纹理变化。`studio_regression_x11` 在临时目录内运行模型、窗口、差异审核、基线保护和混合性能比较，退出后清理数据库、插件和截图。需要保留某次报告时，按下文指定新目录。

## S22 帧分析

为已发布检查端点的程序启动 `build/simple-studio --application 应用ID --frame-report build/frames.jsonl`。按 **F10** 开始和停止。默认打开最慢帧，点击[帧分析面板](s11-frames.md)的时间轴直接选帧，或用 **Alt+左 / 右** 翻帧。报告随停止操作逐行追加。按窗口、场景和提交序号关联输入。首次关联的控件名来自采集前快照，后来挂载的控件可能只显示编号。重新按 **F5** 获取当前树。

- 先查耗时最长的主机阶段，再看测量、排列、绘制和声明式绑定各自的调用总数及最慢一次调用。测量扣除嵌套测量，绘制统计控件的 `on_draw`。绑定失效可发生在帧准备之前。热点时间彼此可能重叠，不能和主机分段相加。
- 软件后端提供重绘矩形和物理像素数，零面积表示本次没有重新光栅化。纹理后端按提交记录图片和图集驻留、上传、释放以及图片估算字节数。相邻样本的驻留增量加释放量得到创建数。发生覆盖时，第一个保留帧不推算增量。
- 每次最多保留 120 帧。报告区分没有提交、输入不可用和记录缺失。`elapsed_ns` 包含空闲时间，`host_ns` 计至本帧接纳。`render_ns`、`present_ns` 记录主机调用。GPU 执行时间不可用，`gpu_ns` 为 `null`。

```sh
xvfb-run -a -s '-screen 0 1600x1000x24 -dpi 96 -noreset' \
  python3 -B tools/studio_profile.py profile --runs 2 --out build/frame-runs
```

`performance.json` 记录可执行文件 SHA-256、场景、样本路径、各轮 P50、P95、RSS 和相对关闭采集的差值。每轮启动新进程，三个阶段各提交 30 帧不改变内容的重绘。另行注入 22 ms 绘制延迟，避免混入开销比较。

| 轮次 | 关闭 P50 | 开启 P50 | 停止后 P50 | 慢帧主机 | Pulse #2 绘制 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 1.577 ms | 1.518 ms | 1.458 ms | 23.232 ms | 22.090 ms |
| 2 | 1.414 ms | 1.393 ms | 1.388 ms | 23.607 ms | 22.094 ms |

该组短采样受调度和预热影响，不能据负差值断言采集有加速作用。另一次资源更新定位到 `Bound #5` 的绑定，软件重绘矩形非空。Xvfb 下的 OpenGL 软件驱动实测一张 2 × 1 图片纹理创建、驻留 8 B 后释放。

### F10 面板复核

Studio `7707635` 与 libsimple `eb0ab071` 对应的源码联编版本完成了深色、浅色各 96 和 192 DPI 的四组 X11 窗口检查。点击时间轴可跳到首帧，前后翻帧按钮和 Alt+左右可切换相邻提交，「最慢帧」可返回峰值。滚动后可核对热点、请求来源、排列边界和重绘区域。点击目标窗口的 Pulse，输入表显示按下事件由 Pulse 接收并消费。见[实窗截图与读图说明](s11-frames.md)。

在 Studio 根目录执行以下命令可复跑四组窗口检查。脚本为每组启动独立的 Xvfb，检查后按 [README 的清理说明](../README.md#验证产物)删除本轮输出。

```sh
python3 -B tests/frame_navigation.py build/simple-studio build/studio-frame-target build/frame-ui --matrix
```

本次检查覆盖 F10 内的提交前输入表。独立的 F8 和 F9 面板仍沿用原有文本视图，后续改造见[检查器诊断面板计划](simple-studio-roadmap.md#73-检查器诊断面板)。

## APP6 脚本诊断

```sh
python3 -B tools/studio_project.py center examples/books --observe revision,window
```

点「运行 / 重启」后，项目中心输出区显示命令状态、队列和执行耗时、脚本日志、最近异常及获准显示的标量。省略 `--observe` 不读取模型值。日志由业务脚本写入，字段名单不负责过滤脚本主动记录的内容。该示例使用真实用户数据目录，复跑故障请使用下节隔离计划。命令行可用 `run` 代替 `center` 并加 `--diagnostics` 读取同一事件流。

验证在临时副本中先输入非法金额，再在入库前抛出 Python 异常。项目中心显示 `Edit.gui:10`、`save` 的脚本栈及日志，两个定位按钮打开实际编辑器，复制光标所在行核对了调用声明和抛错语句。修正后仅新增一条记录。另核对 Lua 堆栈、缺失页面资源的绑定错误和缺失应用目录的启动错误。已检查异常区截图、按钮可用状态和鼠标操作。断点、单步及外部调试器接入未纳入本轮。

## S23 持续集成与基线审核

[示例计划](../examples/regression.json)按项目、窗口和用例组织，`parameters` 展开参数，命令数组支持 `{python}`、`{build}` 和 `{param}`。每个用例使用新进程和独立的 HOME、XDG 数据、配置、缓存、状态、运行时及临时目录。工作目录为计划所在目录，需用副本执行源码修改。启动业务代码仍需信任项目。

```sh
xvfb-run -a -s '-screen 0 1700x1000x24 -dpi 96 -noreset' \
  python3 -B tools/studio_ci.py run examples/regression.json --out build/candidate
```

打开 `build/candidate/index.html` 审核截图。`results.json` 供程序读取，`junit.xml` 供 CI 归档。模型、窗口交互和视觉分别标记为 `model`、`interaction` 和 `visual`。运行成功返回 0，用例失败返回 1，参数、版本或计划读取错误返回 2。首次无基线时只生成候选，无法证明像素一致。确认后另行执行批准命令。

```sh
python3 -B tools/studio_ci.py approve --out build/candidate \
  --versions build/baselines --version v1
xvfb-run -a -s '-screen 0 1700x1000x24 -dpi 96 -noreset' \
  python3 -B tools/studio_ci.py run examples/regression.json \
  --target ledger/main --target ledger/edit \
  --versions build/baselines --version v1 --out build/compare
```

不指定 `--target` 时运行全部 11 个用例。模型和交互覆盖 Lua、Python 计数器及 SQLite 记账的新增、修改、取消、删除确认、主题和保存失败恢复。视觉验证使用 ledger 的主窗口与编辑窗口预览，每个窗口各两档宽度、两种语言和明暗主题，共 16 个样本。交互失败时测试在窗口退出前尝试保留现场，视觉报告展示检查点源码行、基线、本次截图和差异图。检查点提供排查起点，不能直接证明像素变化的根因。

测试分别引入错误断言及主窗口字号变化，JUnit 同时记录模型失败和视觉变化，编辑窗口保持通过。浏览器实际查看三图对照，360 dp 英文浅色样本变化 47,175 px。修复复跑通过，原基线逐文件摘要未变。同名版本、未就绪样本、不可比较的配置及语义失败均不能批准。确认预期视觉变化后可以批准新版本。

## APP8.4 原生与混合对照

```sh
xvfb-run -a -s '-screen 0 1600x1000x24 -dpi 96 -noreset' \
  python3 -B tools/studio_profile.py benchmark --out build/scope-bench
```

比较 Python 与 C++ 共 1,024 组、每组 32 点的计算。C++ 使用脚手架插件共用的 [samples.hpp](../examples/counter/samples.hpp)。32,768 个整数结果逐点一致。本次 Python 9.596 ms，C++ 0.656 ms，计时不含进程启动和输出。两端容器分配及运行时成本不同。

窗口使用相同的 600 × 320 波形页面与 120 ms 更新间隔。原生版本移除按钮上的脚本调用，混合版本由 Lua 调用 C++ 服务。跳过首帧，按数据序号对齐第 2 至 21 次更新。

| 路径 | 主机 P50 | 主机 P95 | 完成脚本回调 | 进程 RSS |
| --- | ---: | ---: | ---: | ---: |
| C++ | 3.325 ms | 4.941 ms | 0 | 97,112 KiB |
| Lua + C++ | 3.124 ms | 3.968 ms | 40 | 109,848 KiB |

RSS 取样本结束时的进程驻留量，包含运行库。帧时间不含后台计算等待，不能据此判断全链路速度。报告另列编译错误所在的 `native/service.cpp`、加载时缺失的模块，以及 `counter.math.increment` 在整数上界调用失败的回调。三项故障均只在临时工程注入。

本轮范围为 Linux X11 源码联编。未验证 Windows、原生 Wayland、独立 SDK 或安装包、物理 GPU、Vulkan 驱动及远程设备部署。

## M22 跨文件创作和 Python 动作调试

组件调用内部按 Ctrl+J 可补全当前索引指向的定义中的输入和事件名，包括未保存的定义。F12 导航，项目中心的 references、rename 和整体撤销沿用 M4 工程事务。

在可信 Python 工程的项目中心输入动作名、可选断点行、可选 JSON 参数数组，点「调试动作」。例如在 examples/ledger 输入 `add 36`，按「单步」「定位」「继续」。输入 `edit 45 ["missing"]` 后继续，可用「异常位置」打开抛错行。省略行号或填 0 会停在动作首行。调试会在工程目录启动单独的 Python 进程，执行入口及同步 @action，可能有实际文件等副作用。使用 libsimple 模型和只接收属性发布的测试宿主，显示入口文件中的标量局部变量和模型字段。每次创建新实例。没有附加到运行中窗口，不提供桌面服务、定时器、异步动作或 Lua 单步。

Windows x64、150%、Studio 2b6b194 加本次改动、libsimple 753ccb9d。CTest 11 项通过，覆盖导入输入补全、定义草稿偏移、跨文件重命名及撤销、子进程断点和异常行。另执行以下命令。

```powershell
python -B tests/debug_win32.py build-m6 "$env:STUDIO_PYTHON_HOME/python.exe"
```

实看深色项目中心 36 行断点，单步到 37 行出现 key 为 3，继续正常完成。浅色错误报告显示 KeyError 和 missing，点击异常位置后脚本编辑器定位第 45 行。输入、键盘删除、鼠标、按钮启用状态、行号、焦点和报告可读性通过。截图在构建目录生成。
