# M55 独立设计评审

状态：设计、代码与Linux验收通过。仅使用一位独立评审者。

首轮阻塞：Plan replace不能保证新建无覆盖；前后worker读取实时profile/资源导致场景漂移；prepared事务可能覆盖新的saved基线，新文件逻辑存在不能依赖空文本。修订为Core expected_absent、SourceFile保留buffer的核实接纳、全部swap前复制live saved、显式组applied标记、不可变profile/资源、原生owner审批且IPC仅prepare/status，跨重启只恢复字节不冒充原组历史。连接候选限定GUI，当前场景未覆盖组件明确说明。

第二轮发现Core当前只支持ExpectedAbsent，ExpectedObservation必返回Unsupported。最终收敛按现有SourceFile合同：新建expected_absent；已有文件第二次本地确认明确最后检查与替换仍可能有外部竞态，全组基线与逐项前后核对后force原子替换；无法安全条件unlink的新项保留并报告部分发布，禁止宣称磁盘级原子。

最终结论：55.1–55.4设计门通过，可实施；完成后仍需复核冻结前后GPU渲染、实际本地审批、多文档历史/冲突、保存/恢复、深浅窄窗及项目隔离。

实施期补充均由同一位评审者审阅后实施：保存期间统一工作台冻结与逐项部分结果；逻辑创建和磁盘未创建分离；完整专用保存报告；非模态且不抢焦点的本地审阅允许继续编辑；工作区恢复以活动文档为准。代码门已通过，最终Linux正式新增场景通过，见[m55-linux.md](m55-linux.md)。
