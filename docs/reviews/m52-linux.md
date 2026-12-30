# M52 Linux 验收

状态：唯一独立评审者最终复核通过，52.1–52.4在当前Linux范围完成，M52独立提交。

基线 Studio `ac2b70f`、libsimple `cfc056ea`。当前 Linux 私有 Wayland、Vulkan 共享 GPU 画布。所有故障仅作用于新建测试 worker；截图仅调用明确测试窗口 renderer。未捕获或控制用户桌面。

## 实现与实际结果

- 52.1：诊断关联会话、命令发送／实际处理／等待数、ACK RTT 的最近值、峰值和 P50／P95、实际命令读写字节、语义读取及源码快照写入、批次、源码／已发送／已显示版本。初始快照与更新均计入源码写；更新标记成功发布后才推进已发送。日常不记录输入内容，5秒汇总不逐命令落日志。无变化静态页、命令等待、更新保留和传输失败分别说明。
- 52.2：保留文件 IPC 与共享 GPU 画布。worker 每轮最多64条或2ms预算，不合并输入，按序确认实际消费；宿主 stdout 有界读取。GPU 句柄和 ACK 等待复用 TaskScope，owner 只接纳完成结果并导入纹理。命令超过4096待确认或8MiB时明确过载、一次退役、保留草稿。
- 52.3：同页错误保留上次有效纹理并断开旧输入、caret及语义。纹理 token、FRAME token、当前源码及 digest 配对后才宣称已显示。手动重启保留未保存内容、选区、树折叠、缩放偏移和设计模式；未声明的业务运行状态不恢复。资源热更新无源码 digest 变化仍须新 token 配对，启动场景尺寸改变明确要求手动重启。
- 52.4：正式浅色窄窗及深色／私有IME协议链路均通过：真实点击与键盘 trace、preedit／commit／cancel、静态、30步拖动、三次属性提交、六次切页、语法错误像素保留、停滞时继续编辑、退出后显式恢复；实际命令过载仅在浅色窄窗执行并通过。两主题各暂停 worker 后积压360条，恢复新增7批／9批，最大批量64，最终等待归零。

独立评审曾阻止阶段通过：重复映射同几何的新纹理使边缘滚动暂时布局失效，取消拖动。修复须同时满足当前源码／纹理／FRAME版本、mapped serial和尺寸匹配，仅刷新caret／语义；其余保持正式映射和取消合同。原 M51 正式完整回归保留原断言通过，包含边滚松手提交、跨容器拖放／复制、逐步撤销重做、保存重开与缺失／变更文档恢复。组件正式回归也通过；原生双击被接纳后无Down，只在既有导航谓词下支持Space平移启动，未放宽正式位移断言。

GPU 握手故障在首次通知前暂停本次 worker，宿主仍在139ms内完成真实编辑和IPC核对，约2秒后一次超时退役，没有循环重启。清理使用本次临时标识、拥有进程身份的pidfd及测试子进程父退出终止；不按无关进程名结束进程。

## 场景测量与决策

以下来自同一正式脚本在深浅主题各一轮的小工程。耗时包含输入驱动步进、属性验证、源码更新节流和自动化状态轮询，不等于纯 IPC 或输入到光子延迟。字节不计 GPU 图像或磁盘元数据。

| 场景 | 测量 | 消息与快照字节 |
| --- | --- | --- |
| 浅色30步实际拖动 | 整段约2.94秒；结束时累计112个RTT样本 P50 23.4ms／P95 52.6ms | 命令写／读均17,362B；语义读1,830,030B；源码写716B |
| 深色30步实际拖动 | 整段约2.96秒 | 命令约17.3KB；语义约1.88MB |
| 三次真实属性提交 | 浅色单次479–508ms，深色498–591ms | 三次源码快照共2,148B；浅色命令写／读各4,214B、语义读775,981B |
| 每主题六次切页 | 浅色452–563ms，深色592–718ms | 每次新会话初始源码725B；浅色命令104–118B、语义33,496–140,482B |
| 浅色静态6秒 | 无等待，第二次稳定采样语义字节不再增加 | 命令158B；初始语义210,696B、源码716B |

首轮未优化时静态6秒仅158B命令却反复读取约4MiB语义。经独立设计批准，按成功提交帧去重并保留100ms节流与宿主布局重试，消除静态重复输出。本轮支持保留现有IPC；活动拖动的语义树仍是统计到的最大字节项，不声称性能问题全部消除。故意暂停期间P95约4秒包括暂停，不能当正常延迟；RTT窗口最多512样本，恢复后历史故障仍会影响分位数。

## UI/UX 与复跑

实看900dp浅色及深色诊断、停滞与保留画布：摘要文字可读，日志独立滚动，刷新／重启、关闭／复制按钮完整，焦点轮廓可见。首次过高日志区域曾挤压按钮，已修复后复验。覆盖鼠标命中、键盘、中文组合协议、手动恢复与错误状态。协议夹具不替代完整输入法软件验收。

```sh
cmake --build build --target simple-studio simple-studio-preview studio-design-tests -j6
ctest --test-dir build -R '^studio_design_commands$' --output-on-failure
PYTHONPATH=../libsimple/tools/automation python3 tests/m52_preview_linux.py build build/m52-linux \
  --compositor "$PRIVATE_COMPOSITOR" --controller "$PRIVATE_CONTROLLER" \
  --input-driver "$NATIVE_INPUT_DRIVER" --light --narrow --overload
```

深色另用独立输出目录及 `--ime-protocol "$INPUT_METHOD_V2_XML"`，GPU未交付故障用 `--handshake`。M51 同参数复跑 `tests/m51_design_linux.py`。`tests/project_components.py` 必须在明确创建的私有显示器中运行，不能沿用用户桌面。

本轮结果在忽略目录 `build/m52-final-light-6`、`build/m52-final-dark-4`、`build/m52-m51-drag-regression-3`、`build/m52-components-4`、`build/m52-handshake-4`；测量为 `52-scenarios.json`／`52-measurements.json`，日志及PNG需复跑生成，不随仓库交付。初次统计另在 `build/m52-initial-token-1` 定向核对1／1／1且GPU连接。格式化后构建与 `studio_design_commands` 通过。

Windows、物理桌面和完整输入法软件未验；本轮不覆盖真实业务宿主运行状态或广泛大项目性能。阶段结论限当前 Linux 范围。
