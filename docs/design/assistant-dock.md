# Linux 助手 Dock 接入设计与评审

状态：设计完成，静态评审通过，允许实施。范围：Linux；Windows 保持现有接入。

## 需求与边界

采用方案一：复用现有助手网页与独立 Agent 服务，通过 libsimple 的 CefView 离屏适配器把网页绘制到 ExternalView，正文由现有 DockWorkspace 管理。Ctrl+Alt+H、菜单及属性上下文入口一致；隐藏、浮动、回停靠不重建浏览器，不丢失网页草稿。沿用 Studio 现有 Overlay 浮动策略，不扩大为全工作区原生浮窗改造。CPU 离屏是本次默认路径，DMA-BUF 不作为接入前提。

## 生命周期与职责

- main 最先分派 CEF 子进程，提前复制 Studio 命令行。助手运行时保存原始参数，首次打开面板再创建引擎；正常 checkpoint 推进浏览器。
- Workbench 创建时登记助手正文并默认隐藏，使布局恢复能识别其稳定身份。面板包含加载／错误状态、重试入口和可聚焦的 ExternalView。Dock 只移动正文，不持有服务和引擎。
- Agent 沿已有 owner stdin 管道管理生命期。嵌入模式使用现有 serve 模式，经独占 stdout 管道交付一次私有本地 URL；后续入口沿已有实例发现更新上下文。URL 仅留内存，不输出日志、不保存到布局。
- 浏览器导航仅允许本服务的精确 loopback origin；继续使用现有网页鉴权及修改确认，不增加网页调用任意宿主命令的桥接。
- 关闭先检查 Studio 未保存项目；获准后异步关闭浏览器，checkpoint 等待 OnBeforeClose，然后重试窗口关闭。适配器先于 ExternalView 解除绑定，服务 stdin 关闭并回收，CEF 在 Application shutdown 前关闭。
- 服务退出、启动超时或无就绪 URL 均显示可重试错误，不悄悄打开外部浏览器。相同项目已被另一个进程占用时不窃取其服务所有权。

## 构建与交付

Linux 构建依赖可选 native_gui_cef 组件，要求显式 CEF_ROOT 或已安装 SDK 的 CEF 运行库位置。CEF 原版运行资源由现有部署工具复制到可执行文件旁的 cef-runtime；安装布局一致，保持 libcef 直接链接顺序及相对 RPATH。默认保留 CEF 沙箱；隔离测试通过明确环境选项关闭。禁止修改第三方 SDK。

## 静态评审记录

评审方式：实施前逐项对照当前 Workbench、DockWorkspace、CefEngine/CefView、SubProcess 与 Agent serve 契约。

1. 生命周期：正文地址稳定，所有浏览器操作在 UI owner；窗口仍存活时泵到 closed，随后释放借用，通过。
2. 布局：预登记隐藏项再恢复布局，关闭页签只隐藏，不销毁浏览器；采用已有 Overlay 策略，通过。
3. 服务交接：新启动读取就绪 URL，重复请求不重启网页；失败不泄漏鉴权值，owner 管道独立于 URL 通道，通过。
4. 输入与可用性：使用 ExternalView 自带键盘／IME／语义树；打开聚焦正文，窄面板复用网页响应式布局，加载失败提供重试，通过。
5. 依赖部署：libcef 直接依赖顺序、资源邻接及重定位安装必须纳入实际验收；不把只通过编译视作完成，通过。

无阻塞项。实施后需要服务交接测试、现有 CTest 回归、X11 实际输入与 Dock 移动、Wayland 实际打开与缩放、重定位安装启动。真实输入法或图形环境无法覆盖时必须明确记录限制。

## 实测补充评审：首帧前逻辑焦点

实际集成发现：Studio 在收到 CPU 帧后立即设置控件焦点，此时像素可能尚未提交，ExternalView 为保护呈现几何会丢弃该次 Focus 转发；后续点击同一逻辑焦点不再产生 Focus，导致 Chromium 收到按键却没有系统文字会话。评审结论：由 CefView 在普通 poll 中同步 ExternalView 的实际逻辑焦点，并与已有 Focus／Blur／Cancel 回调维护同一状态；不放宽 ExternalView 对未呈现输入的保护。该修正属于共享适配器的状态收敛，适用于首帧和 Dock 移交，允许实施。验收需证明真实输入、隐藏与回停靠均正常。

## 实测补充评审：Wayland 文本剪贴板

在 1.5 倍缩放下实际通过文字输入、浮动、回停靠和草稿保留，但 Chromium 自身的 Wayland 连接没有宿主输入 serial，无法发布系统选择。补充设计：CefViewOptions 增加可选的文本剪贴板读写回调；仅在用户按下 Ctrl+C/X/V 时调用，复制通过 Chromium DevTools 查询当前选区，宿主发布文本，粘贴从宿主剪贴板取得文本后沿现有 ImeCommitText 提交，剪切只在发布成功后删除选区。无回调继续沿原生 CEF 行为。不增加网页任意读取宿主剪贴板的权限。回调与浏览器同处 UI owner，必须先于 Application 销毁完成关闭。评审通过，允许实施；需 X11 与 Wayland 的真实复制、粘贴及剪切检查。

## 视觉验收补充

浮动后实看截图发现原 Column 正文按 ExternalView 上一帧自然高度排列，较小的浮层会裁掉输入区。改用已有 Grid 的 Auto/Auto/Star 有限轨道承载状态、重试按钮和网页，使浏览器视口随正文缩小。评审通过；验收增加输入区必须处于浮动外框内的几何检查，防止只验证草稿语义却忽略可见区域。

## Linux 新版回归补充：加载提示与首帧

新版共享加载占位逻辑在浏览器创建前隐藏正文，但 CEF 会在 poll 时暂停隐藏的离屏视图；等待首帧后才显示会形成循环等待。补充评审：CEF 创建成功后显示 ExternalView，使其能够接纳首帧；加载占位仍到首帧和加载结束才撤下，输入资格继续由 ExternalView 的成功呈现合同控制。WebView2 的原生托管时序不变。此修正复用现有可见性和帧合同，允许实施；需复跑 Linux X11、Wayland 助手及重试、重开检查。
