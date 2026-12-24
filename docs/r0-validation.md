# R0 源码联调记录

2026-12-24，Linux X11，Studio 0.1.0 开发版，框架基线为 `35c775f4` 加本轮只读检查接口及配套改动。两个仓库的源码需配套使用。当前验收范围为源码联编、跨进程只读会话和界面交互。安装版 SDK 编译及安装验收留待功能稳定后处理。

## Studio 回归

按 [源码构建说明](../README.md) 构建，使用 Xvfb 独立显示和临时运行时目录。以下会话测试连续通过三次。

```sh
ctest --test-dir build -R '^studio_session$' --repeat until-fail:3 --output-on-failure
```

| 操作 | 观察结果 |
| --- | --- |
| 目标尚未启动时指定应用 ID | 显示连接失败，启动目标后可从原窗口重试 |
| 读取双窗口目标并选择子项 | 第一棵树有 4 个节点，子项的父编号与根编号一致。日志未出现测试按钮正文 |
| 键盘切换到第二扇窗口，再断开重连 | 第二棵树只有 1 个节点，重连后回到第一棵树 |
| 暂停目标进程，刷新后取消 | 界面可响应取消，恢复目标后可重新连接 |
| 终止目标后刷新，随后重启目标 | 报告断开并清空旧结果，重新连接后可读取新树 |
| 缩到 850 × 550，按 F5 和 Ctrl+Q | 刷新成功，Studio 正常退出，目标仍在运行 |

需要检查画面时，额外安装 ImageMagick，在 Studio 仓库运行以下命令。脚本保存目标不可用、子节点选中、第二个窗口、断开、目标退出和小窗口六张截图。自动断言检查交互与状态，画面需另行审阅。

```sh
xvfb-run -a -s "-screen 0 1500x1000x24 -dpi 96" \
  python3 -B tests/session.py build/simple-studio build/studio-target build/qa-source
```

## 框架回归

在 `libsimple` 仓库使用已启用 NativeGui、测试、工具和示例的构建目录。以下五项通过，覆盖公开头布局、自动化客户端与端点、Inspector 和诊断采集。端点测试通过独立进程读取节点标注，并检查断开后保留的树副本。

```sh
ctest --test-dir build --output-on-failure \
  -R '^(public_header_layout|native_gui_(automation_client|automation_endpoint|inspector|diagnostics))$'
python3 -B tests/native_gui/devtools_discovery_probe.py build build/devtools-probe --dpi 96
```

GCC 和 Clang 均通过公开头及指南示例的 C++23 语法检查。现有 DevTools 的基本发现、连接、检查、断开和撤销发布流程通过。

另加 `--dock` 时，Summary 已显示快照 1 和 7 个控件，复制后剪贴板仍返回先前的应用 ID，后续停靠面板步骤未执行。以 `35c775f4` 的 DevTools 主程序源码链接同一套框架库复测，出现相同结果。该对照只隔离了工具端改动，尚未定位复制失败的原因。

## 实际应用和边界

以启用本机自动化端点的 simple-music 复核，使用临时测试数据。在 96 和 192 DPI 下均可连接。此次样本包含 1 个窗口、64 个节点，端点报告截断，Studio 显示部分树提示。未标注类型的控件可能只显示通用类型。该结果不能证明音乐应用的完整控件数量。

R0 没有后台轮询、远端输入注入或布局归因。下一步按 [L0 样例计划](native-gui-layout-inspector-plan.md#l0) 对照已暴露的诊断字段。其他平台和真实桌面会话仍需单独验证。
