# NativeGui 布局检查器首版执行计划

[Simple Studio 路线图](simple-studio-roadmap.md) · D1 · 2026-12-24 起草 · 代码基线 `35c775f4`

**R0 与 D1 的 L0 至 L3 已完成源码联编验收。** 本页跟踪 R0 的 4 项独立工程任务和 D1 的 16 项功能任务。[L0 联调记录](l0-baseline.md)包含四个可复现样例、字段对照和载荷基线。[L1 联调记录](l1-validation.md)确认使用一次 inspect。[L2 联调记录](l2-validation.md)覆盖布局视图、父级往返和授权拾取。[L3 联调记录](l3-validation.md)覆盖实际应用和采样成本，A4 进入 [D2 设计](d2-layout-tracing.md)。

## 1. 首版要完成的操作

打开已授权的应用，从 Simple Studio 的控件树选择一个按钮，查看它的宽度、边界和裁剪框。切换到父容器检查约束，返回按钮。把窗口从宽变窄，等应用完成布局后手动刷新。开发者应能回答以下问题。

- 哪些尺寸由控件明确指定，哪些由布局决定？
- 当前控件边界有多少落在裁剪框外？父级几何是否也有相同变化？
- 可以去哪个声明位置继续查？如果已知几何无法解释文字缺失，还缺哪项数据？

首版只读。允许使用已有且已授权的拾取、描边和取消操作。布局视图不发起属性覆盖、源码修改、额外测量或强制重绘，也不要求目标应用接入新的调试服务。

<a id="r0"></a>

### R0 验证独立工程与跨进程连接

**归属**　R0 和 L2 在 `simple-studio` 开发。L0 的可控目标和产品集成测试放在 Studio，SDK 内部诊断与协议断言留在 `libsimple`。L1 由 SDK 交付端点与公开接口，Studio 负责消费。L3 分仓验证后进行联合验收。

- [x] **R0.1 独立工程与源码联编。** 本仓库使用 C++23 和 CMake，默认以同级 `libsimple` 源码联编。支持 `STUDIO_LIBSIMPLE_SOURCE_DIR` 指定检出目录，Studio 只包含公开头。产品计划已迁入本仓库。
- [x] **R0.2 只读会话。** 完成显式连接、握手、`ping`、窗口枚举、控件树读取、取消和断开。窗口切换时更新节点和采样信息。
- [x] **R0.3 复用边界。** 框架提供只读 `InspectionClient`。连接、请求和树解析与现有 DevTools 共用。Studio 负责选窗、手动刷新、节点选择和展示，不依赖内部 JSON 或 Designer 目标。
- [x] **R0.4 源码联调。** 使用构建目录内的 Studio 和目标进程，验证目标未启动、连接、多窗口、取消、目标退出和重连。实际目标返回部分树时显示截断提示。详见 [R0 验收记录](r0-validation.md)。

开发期仅使用源码联编。功能稳定后再考虑安装版 SDK 消费验证。下文以 `libsimple/` 标记框架仓库内路径。

<a id="l0"></a>

## 2. L0 建立基线

沿用[双窗口测试目标](../tests/target.cpp)的框架初始化方式，使用独立的[布局测试目标](../tests/layout_target.cpp)固定字体和几何输入。SDK 侧的参考入口为诊断测试（`libsimple/tests/native_gui/diagnostics_tests.cpp`）、端点测试（`libsimple/tests/native_gui/automation_endpoint_tests.cpp`）及自动化示例（`libsimple/examples/native_gui/automation_main.cpp`）。实际应用只用于后续复核。

- [x] **L0.1 构造四个按钮。** 在同一静态页面给 A1 至 A4 分配稳定名称。固定字体、主题和缩放，记录宽窄两档客户区尺寸。除被测变量外保持样式、父子结构和文案一致。先确认各例真的产生预期几何，再固定测试输入。
- [x] **L0.2 记录进程内结果。** 等目标窗口接纳预期布局，用 `Window::inspect()` 记录每例的节点、父级、布局声明、来源、边界和裁剪框。另取首次接纳前的样本，验证没有有效几何时的表现。
- [x] **L0.3 记录独立工具可见的数据。** 保持场景静止，通过 IPC `inspect` 读取同一窗口和挂载节点。逐字段列出进程内值、协议值、工具显示值及缺失原因。两次采样分别保留诊断序号，场景发生变化则重新取样。
- [x] **L0.4 决定首批字段。** 比较常用页面与大树的节点数、逻辑字节、编码后大小、截断和请求耗时。标明 A1 至 A4 各自能确认的事实。若已有字段足以回答某个问题，直接复用。仅将必要缺口交给 L1。

| 用例 | 改动与对照 | 预期观察 |
| --- | --- | --- |
| A1 正常 | 短文案，自动宽度，父级空间充足 | 有效边界全部在裁剪框内，宽度未指定，能返回同一父级 |
| A2 自身限宽 | 仅为按钮设置固定宽度，父级仍有余量 | 能读到固定值，几何可完整落在裁剪框内。不得仅凭声明判定裁切 |
| A3 父级裁剪 | 保持子项尺寸，缩小可滚动父级的视口，再滚动至完整显示 | 至少一次出现部分相交，恢复后交集等于边界。记录父级视口变化，不把正常滚动报为错误 |
| A4 内容过长 | 沿用 A2 的尺寸，换成长文案，保持按钮边界完整 | 画面可见文字省略或裁切。工具只确认控件几何，提示缺少文字测量数据，不读取业务正文 |

**L0 交付条件**　能复跑 A1 至 A4，并从表中分清“没有采集”“没有传输”“没有显示”和“当前数据无法解释”。本阶段不改生产协议或布局引擎。

<a id="l1"></a>

## 3. L1 补齐只读数据

核对 Layout（`libsimple/include/libsimple/native_gui/control_types.hpp`）、DiagnosticNode（`libsimple/include/libsimple/native_gui/diagnostics.hpp`）、快照采集（`libsimple/src/native_gui/diagnostics.cpp`）和端点编码（`libsimple/src/native_gui/automation_endpoint.cpp`）。端点已将快照中的 `layout` 声明和 `overlay` 标记随节点输出。公开客户端从同一节点保留声明、已接纳几何和来源。

- [x] **L1.1 确定字段表达。** 按下表记录字段类型、单位、空值、有效条件和非默认测试值。通过 A1、A2、B1 验证自动、显式零和无上限可区分。保持数值精度到显示环节。
- [x] **L1.2 扩展现有 inspect。** 优先在同一节点传输布局字段和浮层根标记，同步更新仓库内消费者与自动化指南（`libsimple/docs/guides/native-gui-automation.md`）。复用已有节点、来源与几何，保持现有授权范围。检查工具使用真实响应，避免从仅供构树的对象读出默认布局。
- [x] **L1.3 验证预算并选定读取方式。** 用 L0 的相同输入比较修改前后载荷和截断位置，另测节点、深度和编码帧上限。常用样例若从可读变为截断或超限，先评估按选中节点返回详情，再确定最终方案。只保留一种实现。
- [x] **L1.4 固定协议回归。** 在跨进程测试对端（`libsimple/tests/native_gui/automation_endpoint_peer.cpp`）和客户端测试（`libsimple/tests/native_gui/automation_client_tests.py`）相关路径核对字段、错误和权限。对照 A1 至 A4、B1 至 B4，确认断连重连后可重新取样，原有属性、样式与拾取流程仍可用。

| 数据 | 首版含义和判据 |
| --- | --- |
| `width/height`、`min_width/min_height`、`max_width/max_height` | 长度用 dp。宽高空值显示自动，最大值为空表示无上限，最小值 0 保留为数值。自动宽度可能受父槽位拉伸 |
| `padding/margin`、`gap`、`flex` | 内外边距按左、上、右、下显示，用四个不同数值验证顺序。gap 用 dp，flex 为权重，不能当作像素或百分比 |
| `horizontal_alignment/vertical_alignment`、`row/column`、`row_span/column_span` | 对齐显示名称。Grid 行列从 0 开始，自动放置与显式第 0 行分开。跨度是声明，实际轨道尺寸留给 D2 |
| `has_layout`、`bounds`、`clip`、`overlay` | 仅在几何有效时计算客户区 dp 交集。空交集、零尺寸和无有效布局分别表示。浮层标志仅表示浮层根 |
| `parent`、节点来源、属性来源 | 区分节点声明位置和单个属性来源。Direct 属性有声明位置也不能推断最终写入者。缺少来源时显示未知，不按名称猜测文件 |
| `scene/window/sequence`、`frame`、`truncated` | 诊断序号与业务帧号分开展示。当前声明和最近接纳几何可能来自不同时间。不能将两次响应拼接成同一次布局 |

Canvas 偏移、Dock 边、精确轨道分配、文字期望尺寸和完整裁剪来源暂缓。若 L0 样例确实依赖其中某项，先写明哪一问无法回答，再调整字段表。

**预算判据**　当前端点为 `inspect` 设置 256 KiB 逻辑记录预算，编码响应还受 1 MiB 帧上限约束，包含 4 字节帧头。分别测试返回部分树的 `truncated` 与请求失败的 `ResourceExhausted`。两者均不得显示为“没有子节点”。若改为额外取样，需处理旧样本对样式操作失效的问题，并提示用户重新选择。不得借用语义树分页拼装诊断树。

<a id="l2"></a>

## 4. L2 在 Simple Studio 中完成排查

在 Studio 复用 R0 的会话、树和选择状态。现有工具的 inspect 和 describe（`libsimple/tools/simple-native-devtools/main.cpp`）只作行为参考。对照应用内 Inspector（`libsimple/src/native_gui/inspector.cpp`）与现有测试（`libsimple/tests/native_gui/inspector_tests.cpp`），统一同一字段的含义。首版不要求重建应用内面板。

- [x] **L2.1 接入布局视图。** 沿用当前树选择，按当前声明、已接纳几何、父级与来源分组。未选择时说明如何开始。手动刷新后若当前节点仍有效，保留布局页与选中项。键盘从树进入详情再返回时保留选择。
- [x] **L2.2 展示几何关系。** 同时给出边界、裁剪框、交集和单位。对 A3 显示哪一侧超出及差值，对 A4 只提示无法判断文字是否完整。用下方数值例固定计算，在显示前不取整。
- [x] **L2.3 实现父级往返。** 在同一快照内从子项跳父项再返回，树、详情和定位同步。根节点、子树外父级和截断导致父级缺失时给出不同提示。父级跳转不触发隐式采样。
- [x] **L2.4 处理刷新与失效。** 用连接、窗口、Scene 和挂载节点身份检查选择。断连、换窗、节点重建时清空旧详情与返回路径。拾取后目标未出现在样本中时明确提示，不选第一行代替。授权不足时仍可用树选择。

**数值例**　按 `(x, y, width, height)` 输入边界 `(24, 12, 96, 32)` 和裁剪框 `(0, 0, 100, 64)`，交集应为 `(24, 12, 76, 32)`，右侧超出 20 dp。补测完全相离、贴边、零宽和小数坐标。几何相交不能证明实际无遮挡、可点击或文字完整。

<a id="l3"></a>

## 5. L3 验收和交付

- [x] **L3.1 软件回归。** 跑第 6 节现有测试和新增断言。用同一批框架源码重建 Studio 和可控目标，在独立进程复查 A1 至 A4。当前开发阶段采用源码联编，安装应用与独立 SDK 消费另行验证。
- [x] **L3.2 真实操作与画面。** 在当前 Linux X11 环境交叉覆盖 96／192 DPI 与浅／深主题。实际选择、拾取、取消、查看父级、返回、缩窗、滚动和刷新。检查窄面板、长路径、单位对齐、焦点、键盘可达性与鼠标命中，逐项查看画面。
- [x] **L3.3 实际应用与成本复核。** 优先用 `simple-music` 的均衡器预设和动态重置按钮核对不同来源。未开放拾取则从树选择。用相同窗口和输入比较未连接、连接空闲、主动刷新三组，确认没有新增空闲采样、逐帧布局跟踪或由检查触发的业务绘制。
- [x] **L3.4 发布使用说明和结果。** 在 Studio 仓库写出 A3 的定位步骤和 A4 的解释边界，记录产品验收结果并回填路线图。SDK 侧更新诊断指南（`libsimple/docs/guides/native-gui-diagnostics.md`）、能力地图（`libsimple/docs/guides/capability-map.md`），将 SDK 回归结论加入评审目录（`libsimple/docs/reviews/README.md`）。若最常见遗留问题仍是文字空间或父级分配，带着失败样例启动 D2 设计。

| 补充用例 | 操作 | 通过条件 |
| --- | --- | --- |
| B1 非默认布局 | Grid 自动与第 0 行、跨列、四边不同间距、非默认对齐、显式 flex | 进程内、协议和视图含义相同。换 DPI 后单位仍为 dp |
| B2 几何时机与层级 | 首次布局前、隐藏或折叠、合法零尺寸、普通节点和浮层根 | 依据 `has_layout` 判断，未接纳时无伪造的零矩形。浮层根与子项可辨 |
| B3 部分树与资源上限 | 缩小深度和节点限额、仅取子树、构造超额响应，再请求小树 | 区分部分结果、无父级数据和失败。恢复后能查看新样本，旧结果不会冒充新结果 |
| B4 权限与身份 | 仅只读连接、获准拾取后取消、同名节点重建、跨窗和断连重连 | 未授权无法开启拾取或描边，截图权限独立。没有误选、残留描边或跨连接复用 |
| B5 来源与隐私 | 对比带位置的 `.gui` 实例、无标注 C++ 控件和输入框 | 来源按已有元数据显示。新增载荷与记录不含输入正文、密码、预编辑或业务模型值 |
| B6 刷新与成本 | 静态页面和大树分别对照改动前后，固定采样次数与窗口状态 | 记录成功次数、耗时中位数与高分位、字节量和截断率。出现新增空闲工作或常用样例退化时回到 L1.3 |

## 6. 复跑入口与推进记录

### 6.1 Studio 源码联编

按 [README](../README.md) 构建。当前 `studio_session` 运行双窗口目标进程，检查父子关系、换窗、取消和重连。`studio_layout_baseline` 对照进程内快照和 IPC 响应，复查实际 Studio 的节点选择和截断提示。L1 已改为逐字段对照布局值，并保留几何、样本身份和预算检查。

### 6.2 SDK 既有回归入口

以下命令从 `libsimple` 仓库根目录执行。将 `build` 指向已配置并启用 NativeGui 示例、工具及测试的构建树。当前的发现探针只检查 SDK 自带 DevTools，Studio 需在自己的测试中覆盖布局视图。截图仍需人工查看。

```sh
build=build-retire/full
out=build-validation/layout-inspector
cmake --build "$build" --target native_gui_diagnostics_tests native_gui_inspector_tests \
  native_gui_automation_endpoint_tests libsimple_native_gui_automation libsimple_native_devtools
ctest --test-dir "$build" --no-tests=error --output-on-failure \
  -R '^native_gui_(diagnostics|inspector|automation_endpoint|automation_client)$'
for dpi in 96 192; do
  python3 -B tests/native_gui/devtools_discovery_probe.py "$build" "$out/light-$dpi" --dock --dpi "$dpi"
  python3 -B tests/native_gui/devtools_discovery_probe.py "$build" "$out/dark-$dpi" --dock --dpi "$dpi" --dark
done
```

建议按 R0 独立工程、L0 样例、L1 协议与消费者、L2 工具与交互、L3 验收与指南分批交付。每批以对应测试和文档一起收尾。首版交付要求 A1 至 A4、B1 至 B6 有实际结果，必需交互和画面通过。未执行项单列待验。其他平台独立记录。

| 阶段 | 状态 | 下一步或待补证据 |
| --- | --- | --- |
| R0 | 已完成 | [Linux X11 源码联编与联调记录](r0-validation.md) |
| L0 | 已完成 | [四个样例、字段对照和两档载荷](l0-baseline.md) |
| L1 | 已完成 | [只读布局数据与载荷对照](l1-validation.md) |
| L2 | 已完成 | [布局详情、树定位和拾取](l2-validation.md) |
| L3 | 源码联编已完成 | [A1 至 A4、B1 至 B6、真实应用与成本](l3-validation.md)。安装态后置 |

完成一项后勾选任务，更新本表中的实现版本、复跑入口和遗留项。运行日志、原始响应、截图和性能数据放入已忽略的 `build-*/` 目录。文档只保留脱敏后的复跑方式、结论和限制。
