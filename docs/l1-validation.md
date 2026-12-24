# L1 只读布局数据联调

2026-12-24，Linux X11，Studio 0.1.0 基于 `d5dae01`，libsimple 基于 `34d6eb31`，两边配套本轮源码。沿用 [L0 的页面、字体、窗口和计时方式](l0-baseline.md)。本阶段交付协议与读取能力，布局详情界面进入 [L2](native-gui-layout-inspector-plan.md#l2)。

**决定**　继续使用一次 `inspect` 读取整份诊断样本。普通页面仍完整，大树的截断位置未提前。无需额外的选中节点详情请求，也不通过语义树分页拼接几何。

## 读取合同

在 `InspectionTree::nodes` 读取布局、来源、浮层根和几何。虚拟树只用于展示和定位。框架端点与公开客户端共用字段定义，布局数值沿用 NativeGui 原有合法性检查。Python 的 `window.inspect()` 保留原始诊断样本与截断标记。

| 数据 | 宽窄窗口和非默认值的验证结果 |
| --- | --- |
| 宽高 | A1 宽度为 null，A2 为 144，零宽控件为 0，Grid 样例保留 80.25 dp。空值、显式零与未知声明可区分 |
| 最小及最大尺寸 | 普通按钮最小为 0，最大为 null。Grid 子项最小为 20 × 12，最大为 100 × 40 |
| 内外边距 | 按左、上、右、下分别往返 (1, 2, 3, 4) 与 (5, 6, 7, 8) |
| 间距、权重、对齐 | gap 为 2.5 dp、flex 为 1.5。普通样例与 Grid 子项覆盖 Stretch、Start、Center、End |
| Grid | 自动行列为 null，显式行列为 (0, 0)，行列跨度均为 2。轨道实际尺寸未传输 |
| 几何有效性 | 首次提交前和折叠节点均无有效几何。已接纳的零宽控件保留有效标记 |
| 浮层、来源与帧号 | 仅弹出层根为真，子项为假。节点保留文件、行列和父级。提交帧号与诊断序号独立 |
| 未报告的数据 | 缺失整个布局对象或浮层标志时，C++ 对应 optional 为空。对象内的宽高 null 表示自动。格式或取值错误返回 Protocol |

首次接纳前从进程内检查，后续以相同窗口、场景、挂载身份、提交帧对比。以一次 96 DPI 运行的窄窗为例，进程内和 IPC 分别为序号 39 和 40，均对应提交帧 3。A3 宽度声明 144，边界 (144, 319, 144, 40)，裁剪框 (144, 319, 112, 40)。F6 后序号 41 和 42 对应提交帧 4，可见交集宽恢复到 144。A4 外框仍完整，无法依据这些字段判断文字是否显示完整。Studio 另行连接，复核了选中 A3 和父节点身份。

## 载荷与开销

每组预热 3 次，正式请求 30 次。表中编码大小为 DevTools 标准输出的紧凑 JSON 响应字节，去除换行。时间包含测试进程与常驻 DevTools 的管道通信、IPC、诊断采集和编解码，未计入 Python 解析和界面绘制。不同运行的耗时会波动。

| 场景 | 返回 / 完整节点 | 逻辑字节 | 编码字节 | 中位数 / P95 | 成功 / 截断 |
| --- | --- | --- | --- | --- | --- |
| L0 普通 | 15 / 15 | 49,170 | 65,272 | 2.37 / 3.03 ms | 30 / 0 |
| L1 普通 | 15 / 15 | 49,170 | 70,028–70,029 | 2.44 / 2.86 ms | 30 / 0 |
| L0 大树 | 77 / 257 | 262,144 | 352,010 | 11.96 / 13.52 ms | 30 / 30 |
| L1 大树 | 77 / 257 | 262,144 | 376,420 | 13.40 / 15.13 ms | 30 / 30 |

编码增加约 7.3% 和 6.9%。大树完整采集为 876,490 逻辑字节。256 KiB 限额下第 77 个节点的名称仍为 Item075，类型缺失，和 L0 一致。界面必须保留部分树提示。独立的超限测试用长声明位置触发 JSON 转义，使响应超过 1 MiB 帧上限，得到 ResourceExhausted。同一连接随后成功读取两节点部分树。

## 回归与复跑

- Studio 源码构建的 `studio_session` 和 `studio_layout_baseline` 各连续通过 3 次。后者逐项核对布局、浮层标志、节点来源和几何，覆盖 A1 至 A4。截图另行核对了实际 Studio 选中 A3 和 DevTools 检查结果。
- 框架的公开头布局、Python 自动化客户端、UI 源码、自动化、端点、Inspector 和诊断共 7 项通过。端点另跑重复测试和 Xft 192 DPI。GCC 和 Clang 均通过新增公开字段的 C++23 语法检查。
- B1 至 B4 的数据与权限路径覆盖非默认声明、无布局和零宽、浮层层级、节点和深度限制、子树、编码超限、断开重连、只读拒绝交互及截图、获准的样式变更与拾取取消。Python 客户端实际连接样例并读取了部分树、完整树和子树。
- 现有 DevTools 的 96 DPI 基本发现、连接、检查和退出流程通过。未复测 R0 记录的停靠面板剪贴板问题。Studio 的布局面板、跨主题与高 DPI 界面验收、安装版及其他平台留待后续。

在 Studio 仓库按 [README](../README.md) 构建，然后运行以下命令。最后一条需要 ImageMagick。

```sh
ctest --test-dir build --repeat until-fail:3 --output-on-failure
xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" \
  python3 -B tests/layout_baseline.py build/simple-studio build/studio-layout-target \
  build/_deps/libsimple/tools/simple-native-devtools/simple-native-devtools \
  build/l1-evidence --samples 30 --screenshots
```

在 libsimple 仓库使用已启用 NativeGui、示例、工具和测试的构建目录。

```sh
build=build-retire/full
cmake --build "$build" --parallel 5 --target native_gui_automation_endpoint_tests \
  native_gui_automation_tests native_gui_source_tests native_gui_diagnostics_tests \
  native_gui_inspector_tests libsimple_native_devtools libsimple_native_gui_automation
ctest --test-dir "$build" --no-tests=error --output-on-failure \
  -R '^(public_header_layout|native_gui_(automation|automation_client|automation_endpoint|diagnostics|inspector|source))$'
python3 -B tests/native_gui/devtools_discovery_probe.py "$build" build-retire/l1-devtools --dpi 96
python3 -B tests/platform_tests/x11_test_display.py --geometry 2200x1400 \
  sh -c 'echo "Xft.dpi: 192" | xrdb -retain -merge; exec "$1" --reporter compact' \
  sh "$build/bin/native_gui_automation_endpoint_tests"
```
