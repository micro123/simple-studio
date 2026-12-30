# M52 预览可靠性与输入响应设计候选

状态：修订设计已由唯一独立评审者复核通过，允许实施；实现与当前 Linux 验收已由同一位独立评审者复核通过，见[验收记录](reviews/m52-linux.md)。M51 已独立验收并提交（Studio ac2b70f、libsimple cfc056ea）；本阶段只使用一位独立评审者。

## 范围与复用

范围是路线图 52.1–52.4。继续使用 ExternalView、共享 GPU 纹理、当前同构 Studio/worker 文件消息及 stdout 返回、SubProcess 生命周期、UiSourceBuffer 草稿与每页视图；不引入第二套渲染路径，不以 CPU RGBA 替换 GPUView。无 GPU 环境沿现有显式软件能力，不把软件结果当 GPU 通过。

已核对 canvas_bridge.cpp::canvas_command、project_preview.cpp::poll_preview、preview_host/canvas_session.cpp::update/sample、Preview::snapshot/command/source/displayed，以及公开 SubProcess、Window::presented 和 Window::dispatch_external。现状每条命令发布独立 JSON，worker 顺序消费但没有处理确认，只有源稿更新有延迟显示；READY 后静态不出图与处理停滞难区分。现有 5 秒状态日志、启动 10 秒超时和错误保留草稿可复用。

## 会话与可观测性

每次独立快照目录为会话身份，继续使用现有 snapshot 而不增加并行注册表。命令沿既有 u64 序号发送，worker 在实际消费后批量返回 ACK：最后处理序号、该轮命令数及输入种类计数、累计命令读取字节数、单轮处理时间；只回固定数字，不输出文本、剪贴板、源码或环境变量。每个工作台发送命令记录序号和本机 monotonic 发送时间，收到同会话确认时计算往返延迟，而不把跨进程两个时钟直接相减或声称物理输入到光子的时间。统计放 Preview 生命周期内，旧 session stdout/纹理入口随既有 stop/start 断开。

诊断摘要显示会话短标识、发送/处理/等待命令数、最近和峰值 RTT、累计消息读写字节、源码/已发送/显示版本、纹理/语义帧，以及本次等待原因。相同确认序号不得倒退，超过已发送的确认按协议失败报告，格式校验在消息边界一次完成。

静态页：没有未确认命令且无待更新源稿时，无新纹理正常。命令等待超过指定阈值显示输入或命令等待，不以无新画面断定进程卡死。更新中的源稿继续保留上次有效 GPU 画面和已显示版本；worker 拒绝明确显示原因与当前草稿版本。进程退出、纹理传输关闭及命令等待分别显示，不自动无限重启。

## 输入、测量与传输决策

先测当前路径：连续拖动、高频属性修改及切页记录命令数、消息字节、ACK RTT 与源稿到显示延迟。点击、键盘、组合输入、Cancel/Blur 与 Up 保持原先后次序；不得跨关键事件合并 Move。只有测到文件队列造成主要瓶颈后，再通过独立设计复核决定是否迁移现有本机 IPC；本阶段的可接受结论包括保留现有传输并给出实测数据。GPU 图像与语义 JSON 的成本分开统计。

worker 每次 update 有界消费命令，避免持续积压使 UI 更新饥饿；界限依据测量决定，剩余顺序保留至下轮。若加入 Move 合并，只允许连续同手势的 Move，不越过 Down/Up/Key/Text/Composition/Cancel，需额外评审与回归。

## 手动恢复

诊断提供显式重启入口，沿现有 start_preview、remember_canvas 和页签视图恢复设计选区、折叠、视口、当前样例模式，不写项目源码、不保存草稿。运行状态仅沿宿主已经声明支持的字段恢复；未声明的业务状态明确不恢复。失败不导致自动循环重启，重启仍使用当前未保存快照。

## 验收计划

Linux 私有 Wayland 实窗，继续只捕获明确测试窗口渲染内容。覆盖静态 6 秒无新图仍健康、高频输入关键事件顺序、中文 preedit/commit/cancel、连续拖动、快速属性更新、切页后旧会话响应不得覆盖、语法错误保留有效图、SIGSTOP 停滞诊断且编辑器仍可修改、SIGCONT 恢复、SIGKILL 后显式重启并恢复设计状态。故障只作用于测试新启动的 worker PID。

记录消息文件数量与字节、RTT、源稿到显示延迟，比较错误前后草稿逐字一致及恢复后预览树。深浅主题查看诊断摘要、按钮、滚动、焦点与保留画面。Windows 与真实输入法软件不冒充本阶段 Linux 私有协议测试。实施后由同一位独立评审者复核代码及实际验收，完成后 M52 独立提交。

## 具体合同与实施边界

- ACK 是同构私有 stdout 的 `ACK <JSON>` 行，累计字段为 processed（最后处理序号）、bytes（仅 command JSON 实际读字节）、inputs（固定类别次数）；该轮 batch、elapsed_us 仅测命令消费与分发函数执行。宿主命令 publish 成功才递增发送序号，保存 (seq, SteadyTimePoint) 等待项；新 ACK 弹出 <= processed 的项，计算最近确认的最大 RTT 和累计峰值，不与 worker 时钟相减。重复确认忽略、倒退或越界／无效数值明确协议失败，不接纳未来 ACK。
- worker update 每轮最多64条或命令处理累计2ms后让出主线程，保持严格顺序，不合并或丢弃任何输入；每轮有消费才发一次 ACK。较慢的单个同步命令无法抢占，诊断如实反映其耗时。本值是响应性预算，测量后可说明是否需要再调，不声称硬实时。
- 宿主 stdout 与 stderr 每轮分别有界排空；诊断不逐命令写磁盘日志，5秒汇总写 sent/processed/pending/bytes/RTT，ACK 只更新内存。待确认命令最老超过1000ms显示“命令等待处理”，有源稿待更新显示“更新中，保留画面 vN”，无两者显示“静态／已就绪”。无新纹理本身不是错误；静态页面仍可接受输入验证 ACK。
- 同一轮统计还展示 semantic 文件读取字节、source 快照写入字节和命令写字节；GPU 句柄图像不计作 RGBA 字节，也不把语义采样字节冒充输入消息。source->shown 延迟沿已有 changed_at，诊断显示最近值。ACK RTT 包含本机IPC排队与轮询，明确不等于输入到光子。
- 诊断窗口增加手动“重启预览”按钮。先 remember_canvas，保存本会话 alternate/canvas_state/editing 参数，再 stop_preview 后 start_preview，避免现有 start_preview 对活跃画布仅请求 mode 的优化。没有活跃进程时按当前页设计模式重试。不自动无限重启，保留当前 UiSourceBuffer 文本、选区、树折叠、锁定/隐藏、缩放偏移、当前 StudioProfile 设计样例；worker 业务运行状态没有公开快照合同，明确不恢复。重启不使用保存到磁盘的旧稿。
- 停滞时仍可在源码编辑和保留画面上操作，但等待到新帧前不将过期映射当新源稿；语法拒绝保留最后有效画面，进程退出保留失败原因与草稿。既有 stop_preview 的输入断开保留，不把死进程画布当可交互。
- 共性计时、进程、IpcStream、ExternalView 均复用 libsimple。此阶段统计以 Studio 私有命令和源码版本为语义，暂不新增通用库抽象；实测若存在可以独立复用的公共缺口，再补设计评审。

## 可重复验收输入和 oracle

新增 tests/m52_preview_linux.py 复用私有 Wayland/窗口 automation。固定 Main Canvas 中 Button、TextBox、TextBlock 和独立 Other；通过正式源码编辑、控件输入和快捷键驱动。诊断面板刷新后读取自动化 ID 的摘要与日志：静态等待6秒无 pending 不报停滞；连续指针和关键 Down/Up、键入、中文 preedit/commit/Esc 后累计类别正确且最终控件文本/按钮状态正确；实际连续拖动、快速源码属性修改、频繁切页记录延迟/字节，不只用 publish 循环代替用户动作。

只对新建 worker PID 做 SIGSTOP，先送输入构成等待，再诊断等待时长，源码修改保持可编辑；SIGCONT 后 ACK 追平并显示当前草稿版本。语法错误修复前保留有效图、后续恢复；SIGKILL 后检查失败提示且不无限新 PID，显式重启后恢复当前未保存稿、选区、树折叠和实际画布缩放偏移；快速切页后 current 页、component、source digest 和显示图树一致。私有 renderer 截图实看深浅主题诊断、窄窗按钮与保留画面。统计写 ignored build/m52-*，报告说明测量环境、样本数、分位数及本机文件队列是否确为瓶颈；不能凭少量平均值宣称性能合格或必须改IPC。

定向模型测试覆盖 ACK 边界与旧会话对象退役，原有 studio_design_commands 与 project_components 回归根据影响复跑。实施后独立代码／实窗验收通过方可勾选52.x并独立提交，Windows 未验。

## 独立评审第一轮修订

1. 同页语法失败的保留画面不继承输入权限：仅同一会话／同一页面已有接纳纹理时保留旧 host 几何和 GPU 画面，清除旧语义入口、canvas_ready 和可写映射，停用转发（包括旧焦点输入）；源码仍可编辑。切页或会话替换立即清旧帧。修复稿必须等纹理标注的 source version 与新语义 sources digest 均接纳后恢复交互。worker 在对应 presented 后更新已渲染 source token，纹理元数据带该 token；SHOWN 只作为 worker 处理完成，不单独更新宿主 displayed。初次 READY 同样不冒充纹理已显示。
2. 阻塞 GPU 握手移到现有 TaskScope worker executor。每个 Preview 最多一项任务：独占移动既有 IpcStream，任务完成发现／连接／read_handle 后将拥有型句柄及流返回，owner 仅校验本 Preview 身份、导入纹理，再把同一流移到 ACK 写任务，ACK 完成再交还会话。worker 每帧等待 ACK，天然一个在途纹理。连接和句柄／ACK 各一次有界等待（2秒）并接收 TaskContext stop；超时立即关闭该流并失败，禁止同流短超时重试。取消会话请求 scope stop，任务捕获只有拥有型资源和固定 ID，不捕获 Workbench/Preview 裸指针，迟到结果只析构资源。owner 不 wait/join；日志和失败提示继续由主线程处理。软件 fallback 沿现有内存图不参与 GPU 句柄握手。
3. 已发送尚未确认超过4096项或8MiB command JSON（含单条）即显式“预览命令过载，草稿已保留，请重启”并退役会话，不继续发布、不静默丢关键事件。已接纳命令按序处理到退役，退役清理输入捕获，不声称退出后所有命令仍执行；新会话从当前草稿重新开始。阻塞故障无需靠无限列表增长才能观察。限额只管理当前预览队列，与助手工具次数无关。
4. 顺序 oracle 复用 NativeGui Window trace_start/read/stop，在测试专用窗口捕获短序列的真实 dispatch 顺序，固定输入只含测试文本；核对 Down/Up、Key、Composition/Text、Esc/Cancel/Blur 的顺序和控件最终状态，无重复。日常统计仍只有类别次数，不记录文本或按键。积压场景通过私有 worker SIGSTOP 后实际高频输入制造至少100条待确认，恢复后证明处理跨多轮（每批<=64，至少两批）且追平，再验证显式过载失败。测试只对自身 worker 操作，不操作用户应用。

设计门最终结论：唯一独立评审者确认三项阻塞闭合，可实施。Preview 单任务槽限制在途操作，TaskScope 使用默认容量避免终态与捕获退役的瞬时间隔拒绝 ACK 续接；流始终独占移动。过载只在 Preview 标记失败，由下一轮 owner poll 统一退役，避免同步 canvas_command 销毁调用者仍借用的会话。

语义去重补充已独立设计评审通过：实测静态6秒命令仅158B、语义树重复约4MiB；worker保留100ms节流，按成功提交frame去重、publish成功才更新计数，采样要求preview_stamp.revision等于当前文档revision。宿主纹理和FRAME配对后若本地布局暂不可用，使用单项presented接线与已有pending重用缓存FRAME，核对session/version，不要求worker为静态页再发图。验证静态稳定后字节不增长、页面尺寸变化后可重新映射。

导航补充独立设计复核通过：正式组件回归的Space+左键序列经Window trace显示为Key→DoubleClick→Move→Move→Up→Key，原生DoubleClick接纳后不会补Down。仅在既有中键/Space/移动模式导航谓词下，DoubleClick同Down启动导航并handle；普通交互双击仍走原位文字。不修改测试位移断言，不改变共享库。

同版纹理快路径已独立设计评审通过：当前source token、FRAME token、mapped serial和纹理／画布尺寸全匹配时，仅沿共用入口更新caret和语义，不因同几何的新纹理反复采样宿主布局。其余仍走正式map；不放宽拖动取消合同。初始快照写入计入source_bytes，spawn成功后sent=source，热更新pending原子发布成功后才推进sent，displayed保持纹理与语义配对后确认。
