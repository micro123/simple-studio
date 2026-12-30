# M51 Linux 验收

状态：独立代码与 Linux 验收通过，可按阶段提交。最终深浅主题组合及缺文件和改版同时恢复的定点复验均通过。设计及针对性评审见 `m51-design-review.md`。

## 基线与范围

Studio 基线 `a9f0da7`，libsimple 基线 `8fb0f95e`。本阶段覆盖路线图 51.1–51.4，不包含 M52 及其后续能力。所有 UI 运行在测试新启动的私有 Wayland 合成器，Studio 使用 Vulkan 共享 GPU 画布；实际虚拟指针／键盘和独立进程预览。常宽 1080 dp 深色、900 dp 浅色窄窗。截图只调用明确连接窗口的 renderer，不捕获用户桌面。

## 验收与修复

| 范围 | 实际操作与结果 |
| --- | --- |
| 工作区 | 设计、代码、调试布局往返；每页 Canvas/Split/Code 偏好落盘，活动页改模式立即退出也能恢复。Other 保留表达式选区和 Split；Settings 保留 80% 缩放及非默认视口，重开后比较实际相对偏移。 |
| 异常恢复 | 移除非依赖 Settings 并修改 Other 源码后重开；Main Code 可用、Other 仍为 Split 且旧选区未恢复，磁盘新稿不变。MessageBar 同时保留两项异常，普通属性定位不覆盖；关闭后文档及视图不变。 |
| 属性 | 中文“宽度”和类型路径 TextBlock.Width 精确匹配行；收藏 Width 在常用列表置顶；折叠分类、查询临时展开、清除查询恢复折叠；多行完整值可查看。 |
| 路径和菜单 | 面包屑按内容行高，底部无重叠，窄宽度使用省略入口。实际右键、重叠菜单及方向键 Enter 选择 Lower，源选区和路径同步。 |
| 原位文本 | 原生双击，Esc 保留源码，中文、引号、Shift+Enter 多行提交，逐字 Undo/Redo 与保存。表达式 Text 双击只定位完整表达式，源码不变且无可写浮层。 |
| 输入法 | 私有 input-method-v2 协议夹具实际通过合成器向 Studio 送 preedit/commit，组合期间 Enter／Esc 不提交源码或关闭编辑；组合结束继续输入。此为协议接线验证，未冒充完整输入法软件与物理设备验收。 |
| 拖放 | 从空白 Settings 页使用工具箱添加 TextBlock 和两 Panel，再用真实属性编辑构建布局。首次拖未选节点，跨两容器移动、Ctrl 复制，核对实际父级和数量；每一步全文 Undo/Redo，保存／重开与磁盘全文相同。 |
| 边缘滚动 | 指针停在边缘后两次有效采样持续位移；Esc 后偏移与源码稳定。另一次边缘松手核对父 Root、Canvas.Y 移向目标、滚动停止，单步撤销恢复整篇原稿。 |
| 对齐 | Ctrl 三选、Panel2 为主选，实际左对齐后三项 Canvas.X 均为 180，单步撤销恢复原稿。分布数学和绑定／非法位置拒绝沿模型测试。 |
| 布局 UI | 最后实看发现调试检查器隐藏正文仍施加中央最小宽度；非调试布局显式隐藏主 Dock 的检查器，保留诊断接线和独立浮窗。修复后 900 dp 来回切换，分类和搜索实际 clip 完整，图已查看。 |

实际链路修复了指针按下刷新选区造成捕获取消、边缘滚动新帧／Up 优先、Ctrl 短按／Alt 短按与成功拖放单选、异步文本提交取消、菜单 ConnectionGroup 重建及短暂布局失效等问题。所有针对性设计先独立复核通过后实施。

共享 PropertyGrid 增加同分类来源顺序选择，并用 TextArea 呈现完整字符串，单行 Enter 编辑保持；多行通用提交仍沿 ValueEdit 既有单行合同，静态 Text 的多行写入通过原位／源码入口。两个公共窗口用例共 49 项断言通过，覆盖默认排序恢复、只读四行显示／聚焦无写、单行提交及撤销。这是当前源码用例与当前消费库对象的隔离链接验证，不冒充全库回归。

## 复跑与产物

构建：`cmake --build build --target simple-studio simple-studio-preview studio-design-tests -j6`。

模型：`ctest --test-dir build -R '^studio_design_commands$' --output-on-failure`，通过。

组合：`PYTHONPATH=../libsimple/tools/automation python3 tests/m51_design_linux.py build build/m51-final-dark --compositor "$PRIVATE_COMPOSITOR" --controller "$PRIVATE_CONTROLLER" --input-driver "$NATIVE_INPUT_DRIVER" --ime-protocol "$INPUT_METHOD_V2_XML"`；浅色另选输出目录并增加 `--light --narrow`。协议夹具需要 PyWayland 和公开协议 XML，只生成绑定，不修改协议或第三方源码。

公共窗口用例位于 `libsimple/tests/native_gui/property_grid_tests.cpp`，筛选 `[property-order],[property-multiline]`。实际隔离运行日志 `build/m51-baseline/property-multiline-run-7.log` 为两个用例、49 项断言。

既有 `tests/project_components.py` 全部原断言保留，仅增加缩放／布局及临时 Space 平移前的焦点同步。唯一独立评审者在两个私有 Wayland 会话运行正式脚本通过，输出 `build/m51-components-review/focus` 与 `focus-repeat`。

最终完整组合输出 `build/m51-final-dark-10`（深色、私有 IME）与 `build/m51-final-light-8`（浅色窄窗），均通过并实看；布局修订的快速实测 `build/m51-layout-2` 通过。恢复补丁定向输出 `build/m51-recovery-4`，复用最终完整组合已保存的 workspace 与项目，用正式脚本末段逐项断言；通过并实看消息完整、关闭按钮可用。正式 `tests/m51_design_linux.py` 已纳入同一末段。源码折叠／文本滚动没有新增实际 oracle。以上目录均忽略、不提交，复跑生成，不构造对外证据链接。

## 平台与限制

Linux 当前范围；Windows 未验。既有源码折叠与文本滚动恢复入口沿用，本阶段没有新增独立实窗断言；不得把已验证的选区、视图及画布偏移恢复扩展为这两项的新验收证据。没有调用真实模型，没有修改用户工程。完整输入法软件实验未能进入测试合成器键盘抓取，已用私有协议夹具明确替代该接线测试，不冒充完整软件通过。通用 ValueEdit 的多行提交没有开放。M52 诊断／队列和后续阶段不在本次提交中。
