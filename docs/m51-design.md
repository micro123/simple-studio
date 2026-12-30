# M51 设计器与工作台体验

状态：独立设计、实现及 Linux 软件与 UI 验收复核通过，可按阶段提交。评审见 `reviews/m51-design-review.md`。

## 范围、基线和门禁

范围保持路线图 51.1–51.4：工作区、控件库、属性、选区路径、静态文本编辑、重叠选择、拖放、对齐及组合验收。不加入 M53 约束分析、M54 多画板或模型调用。基线 Studio `a9f0da7`、libsimple `8fb0f95e`；两库原工作区干净。

按用户要求，每阶段使用一位独立评审者，不使用三角色流程。先设计独立复核通过，再实施；实施完成后另行独立代码和验收评审。设计门判断合同是否足够实现，不能因未来测试脚本尚未编写而要求先实施。设计通过不代表功能或平台验收通过。M51 复用 libsimple 公共 API；下述属性表顺序扩展已经独立复核通过。

## 现有能力和缺口

复用 DockWorkspace 的快照／恢复、Workspace 的视图和草稿记录、UiSourceBuffer 的版本与历史、DesignSnapshot 隔离候选、PropertyGrid 分类折叠与完整值、UiSource 查询、现有拖放／复制／对齐／分布和 GPU 预览。当前缺口是页签 view 落盘、常用属性与中文检索、画布路径与上下文入口、双击文本、重叠选择、边缘滚动和 Linux 组合验证。不得以“源码已有”替代验证。

## 51.1 工作区和控件库

- `Workspace::View` 增加与现有 `Tab::View` 对应的 `mode`，合法值 `canvas|split|code`；显式文档视图动作（画布／拆分／代码）立即同步当前 Tab::view，保存以 tab.view 为准；工作区布局切换、启动恢复和打开文档应用显示只改变实际显示，不覆盖页签偏好。当前页保存前调用 remember_canvas。JSON 增加整数 `version: 2`。文件 `format` 仍是 `simple-studio.workspace`。
- 旧记录缺 version 按 1 读取、缺 mode 使用 canvas；版本高于 2 或 mode 非法明确报错。只扩充既有工作区读取，不新增迁移层。mode 与文件 digest 无关；源码选区、折叠和画布位置只有 digest 匹配才恢复。失配提示“文档已变更，仅恢复视图”，不伪造旧节点。保留现有 dirty recovery 冲突处理。
- restore_workspace_views 先赋各页签 mode，再恢复有效选区／视口；启动完成不再强制 select_view(true,true)，而按活动页签 mode 选择。缺失文档按实际已打开页签判断，跳过并在全部恢复结束后统一报告；同时保留布局失败、文件改版与草稿恢复提示，避免互相覆盖。异常汇总放在主内容自动高度区域的既有 MessageBar，默认折叠、换行且正文限高90dp、可关闭而不抢焦点；正常状态栏定位不覆盖它。按完整条目限制3900字节并追加剩余条数，满足公共4096字节合同。此补充已由唯一独立评审者批准。Dock 恢复使用 restore_available 的既有合同；失败保留当前布局，不自行实现分步回滚框架。
- 设计／代码／调试工作区命令进入“视图”菜单，现有命令面板仍可调用。非调试布局显式隐藏已注册的检查器再激活当前文档，避免同中央 tab group 中隐藏正文仍施加检查器 minimum 挤压两侧；只切显示，不断开运行诊断候选会话。此修复经独立设计复核通过。布局切换保留每页签编辑位置和偏移，切回文档应用其 view。控件库沿现有可编辑 ComboBox 的分类、搜索和收藏入口；验证可发现性和窄宽度溢出。

## 51.2 属性和路径

### 常用和搜索

增加“常用”分类并默认选择；集合依次为 Text、Content、Visibility、IsEnabled、Width、Height、MinWidth、MinHeight、MaxWidth、MaxHeight、Margin、Padding、Gap、HorizontalAlignment、VerticalAlignment、Foreground、Background、FontSize、CornerRadius。只投影实际存在的可写属性，保留表达式的只读提示；其余属性通过“全部”访问，不对自定义类型假造字段。收藏字段并入常用并置顶，其余稳定按上述名单排序；不改变 underlying 属性声明／值。

应用私有属性词典以原名为键：Text=文本、Content=内容、Visibility=可见性、IsEnabled=启用、Width=宽度、Height=高度、Min/MaxWidth=最小/最大宽度、Min/MaxHeight=最小/最大高度、Margin=外边距、Padding=内边距、Gap=间距、Horizontal/VerticalAlignment=水平/垂直对齐、Foreground=前景色、Background=背景色、FontSize=字号、CornerRadius=圆角；未知属性显示原名。中文名与源码名同时可见，不改 PropertyGrid 公共 API。SelectionProperty 私有投影增加 label 和 owner_type；搜索对 name、label、owner_type+'.'+name 做 UTF-8 精确子串、ASCII 大小写不敏感匹配。混合选区 owner_type 为空，只匹配公共字段名与中文；空查询恢复分类。

保留现有分组折叠、收藏和表格列宽。实测发现默认 TextBox 无法呈现含换行字符串；经独立设计复核通过，在共享 PropertyGrid 按来源准确字符串类型使用 TextArea，显示一至三行并可滚动／选择／复制，Enter 提交、Tab 导航、Esc 取消保持，数字、枚举与专用编辑器不变。只读字符串同样展示，仅读取不写回；通用属性表提交仍沿单行 ValueEdit 合同，多行 Text 用画布原位或源码修改，不扩大 Inspector 协议。长字段名 Tooltip 展示中文名和完整路径；共享字符串属性编辑器保留完整值、可选择和复制，禁止只读表达式经此入口被覆盖。

### 选区路径和上下文

CanvasGrid 增加一行 BreadcrumbBar：相对文件 → 组件 → 祖先 → 当前节点，匿名节点显示类型，实例标记“实例”。条目 key 使用本次 active-file/revision/node 的应用私有映射；不持久化 NodeId，不额外引入 digest DTO。刷新从当前 UiSourceSnapshot 重建；切页／源码变更先清旧条目，再在新快照和 design_node 有效时填充。预览短暂失联可显示源码选区路径，但禁用依赖画布几何的动作。

点击祖先调用 pick_design 并定位树；文件／组件条目只定位本文件组件声明；实例的“定义”沿现有索引跳转，不假装匿名运行实例是定义。运行模式显示只读路径，不可编辑运行模型。

画布上下文复用 StructureMenu 的复制、粘贴、重复、删除、父级和重命名，并增加源码定位和“选择重叠控件”；保留 CanvasAsk 助手子入口。源码定位总可用（须有来源），动态／重复挂载仅可定位；锁定／隐藏不可改；根节点禁删除／移动；多选用现有 common action 权限。对齐／分布仍复用设计选项入口，在菜单明确提供入口而不复制算法。禁用项有可读原因。Shift+F10 使用当前选区上下文。

## 51.3 编辑和手势

### 原位文本

使用现有 InputEvent::DoubleClick 或设计预览 Down 中的原生 clicks=2，不自行计时判双击。只接受单一且唯一挂载的静态 TextBlock；查当前节点 Text 属性，恰有一个且为字符串 literal 时用正式 read_literal 读取。锚点是控件与 viewport 裁切后的可见交集，在该处开启 Popup+TextArea，完整保留多行原值，普通 Enter 提交、Shift+Enter 换行、Esc 取消；不是重用控件重命名回调。

Workbench 私有可选编辑记录保存 file index、revision、node 和 Text.value range。打开前 cancel_drag。Enter 在 !window.has_text_composition() 时核对 file/revision/node/range，调用候选 doc.set_literal(..., Json(text).dump())，通过 commit_design 完整验证后进入一条源文档历史；失败保留编辑文字并提示，绝不以旧快照覆盖新稿。Escape 或失焦取消且不提交；组合输入中的 Enter 优先留给 TextArea，不触发提交。切页、撤销、重载、源码 revision 变化、模式切换、关闭均关闭编辑框。普通同版画面新帧不取消，只有源码/会话身份变化才取消，以免动画妨碍输入。 异步验证期间文本框只读但允许 Esc；私有编辑记录保存既有验证请求号，取消同步撤销匹配请求，迟到响应只消费不接纳。拒绝或组合输入导致未接纳时恢复可编辑并保留原文，同时恢复属性操作。

Text 为 bind(...)、resource(...)、trn(...) 或其他表达式时，双击定位完整 Text.value 的源码范围（不追算运行结果）；动态模板定位其声明的 Text.value；导入实例通过现有来源／定义索引定位拥有声明的文件。来源不唯一、缺 Text、重复 Text 或无源码时明确提示并保持只读。若无直接文字来源，不生成或覆盖本地 Text。

### 重叠选择与焦点

从现有 canvas_sample 的同一完整快照按逆绘制树顺序枚举命中 bounds∩clip 的候选，叶节点在先；去重源节点，仅保留可定位、可见、非 canvas_blocked 的项。没有真实 z 元数据时明确使用当前采样树反序，与现有 canvas_hit 一致，不宣称任意三维 z。动态只读节点可定位但不可拖动；一对多映射只保留实例定位动作。

用画布上下文“选择重叠控件”列出候选（类型、名称、父级），方向键选择并 Enter 激活，Esc 取消；保留 Tab 正常焦点遍历，不拦截 Tab/Shift+Tab。这个单点菜单满足重叠选取且有键盘替代，不增加跨帧候选缓存。菜单动作捕获 file/revision、现有 preview snapshot 会话、选区和 stamp，执行前核对会话／选区／revision／dependencies 与编辑状态，帧序允许同版递增但不能回退；过期提示重新打开。此放宽已由唯一独立评审通过，避免选区高亮帧使合法动作失效。选中后调用 pick_design，路径和树同步。

### 自动滚动、距离和事务

复用现有 Gesture/source revision/stamp 保护和 drop/arrange_canvas。拖动复制修饰键沿现有 Ctrl 规则；不改变 Alt 框选。主选就是已有 selected.front()/design_node；扩选插入头部，移除主选取下一项，显式验证构造 CanvasItem 时主选排首，不另加 primary_selection 状态。分布沿几何排序，固定两端。

Workbench 增加一个仅 active drag 时启用的 TimerHandle，16 ms FixedRateSkip、当前主线程执行器，记录最近 root 坐标和修饰键；距 viewport 可见边缘 24 dp 内以每次最大 8 dp 滚动（最大 500 dp/s），无 elapsed 累加补偿。仅普通移动、复制和工具箱拖入有效，框选、resize、pan、Grid 轨道调整不启动。回调先核对现有 gesture、active file、source revision和会话，滚动后用当前同版几何重新计算落点／guides；不发布源改动。preview frame 更换而 source dependencies 未变时重采样同一映射；版本／会话或来源身份变化则取消并提示。任何 sample 截断／失败时停止。

按下时只记录命中节点与抓取偏移，不立即改变选区。短按释放后选择节点，Ctrl 短按扩选；拖动期间按记录节点验证唯一挂载与编辑权限。成功释放走原有候选验证及单次历史提交，并选择接纳后的节点；取消或拒绝保持原选区。无修饰短击已是唯一选中的节点时不重复发布选区／源码定位，防止无意义的布局失效打断后续双击；Ctrl 与多选收敛仍走原选择入口。这样避免按下时重建属性面板与路径使布局失效、取消原生指针捕获。上述调整已独立设计复核通过。

停止统一走 cancel_drag：Up/drop、Escape、Blur/Cancel、切页、切预览模式、源码版本变化、宿主退出、错误和析构均 cancel timer，清除指针记录。只使用既有 owner 定时器和手势，不增加 generation 注册表。停住指针仍能滚动，移出热点停止。实际验收后的针对性设计复核通过：滚动后等待宿主有效布局再重放同版 Move，不在无布局时反复累加；同修订/依赖允许手势帧递增并更新最后帧，单次事件和落点仍须来自当前接纳帧。真实 Up 以宿主客户区坐标在现有 pending/timer 槽处理并优先于后续 Move，停止滚动，合成 Move 不能提交；原 Up 仍转发 worker 保持捕获配对。Esc/Cancel/Blur 立即清本地手势，迟到回声不恢复手势。

距离提示复用 Guides 和状态文本，补充父级四边与最近兄弟的 dp 数值，按 viewport zoom 换算。跨容器／复制／对齐只在现有候选校验成功后发布一个历史步骤。动态子树的结构编辑由 UiSourceBuffer 既有入口验证，不复制绑定语义；Workbench 在 candidate 前核对 canvas_blocked、唯一挂载、locked/hidden 与同组件权限，model place_node 只补实际遗漏的 dynamic 检查。拒绝时真实文档文本、revision 和历史不变，不要求未发布临时缓冲从未被创建。

选区属性菜单因命令浮层关闭而短暂失去画布布局时，通过公开 presented 信号等待一次成功布局接纳，回调自行断开并交由现有 pending 执行。执行时核对文件、修订、选区和画布可见状态；窗口关闭或已有新命令浮层时丢弃。下一次仍无有效布局则提示重试，不持续自投递，也不基于零边界生成对齐动作。此针对性设计已独立复核通过。

## 实施顺序和验证 oracle

同一 M51 阶段提交前，按以下依赖次序实施；不把子步骤冒称新阶段。所有生成产物进入忽略的 build/m51-*，截图分享前脱敏。

| 条目 | 实施入口 | 固定输入与操作 | 自动通过依据 | 实看边界 |
| --- | --- | --- | --- | --- |
| 51.1 | workspace.cpp/project.cpp | Main/Other/Settings 页签分别 Code/Split/Canvas；活动页切模式后不切页立即保存并重开；切三种布局 | JSON version/mode；选区、文本滚动、folded、canvas offset/zoom 与保存值同；缺文件/改 digest 明确状态 | 菜单发现性、停靠遮挡、焦点 |
| 51.2 | selection_properties/selection_panel/Workbench.gui | 选择 TextBlock，查询“宽度”与“TextBlock.Width”，收藏 Width，折叠分类；选择深层匿名项 | 候选字段、收藏顺序、完整字符串和值、Breadcrumb key/选择对应源码；切页不留旧项 | 长名称和值、窄宽度与键盘 |
| 51.3 文本 | design_input + 应用私有编辑浮层 | 双击 Text="设置"；改含引号中文、Shift+Enter输入换行；Enter/Esc；revision冲突；表达式 Text | 单次 undo 恢复逐字源码；redo恢复新值；取消/冲突不改稿；表达式精确选区 | 真实双击、中文 IME 提交与取消、裁切锚点 |
| 51.3 重叠 | canvas sample + ContextMenu | 两个重叠兄弟与父级、选菜单后更新源码 | 候选顺序、下层可选、旧revision动作拒绝、Tab不被截获 | 菜单焦点、鼠标命中 |
| 51.3 拖放 | Gesture/drop/Guides | 800×1200设置页、两个容器，拖到边缘停400ms再drop；复制；Esc/切页/故障取消 | 偏移持续改变、drop实际父级和坐标；每次undo还原；timer取消后偏移稳定；无源稿丢失 | 距离数字、拖动反馈、焦点 |
| 51.3 对齐 | arrange_canvas/现有选项 | 三个不同大小的 Canvas 项，不同选择顺序对齐/分布 | 主选不移动、间隔一致、单步undo；拒绝不改revision/history | 选框和可用动作 |
| 51.4 组合 | tests/m51_design_linux.py | 空白页→设置页→跨容器移动→逐步撤销/redo→保存重开；深色1080和浅色900宽 | 实际磁盘源码与最后草稿相同；工作区状态一致；预览会话和可见树对应当前页 | 逐张查看画面、键鼠/IME、滚动裁切 |

模型测试扩充 studio-design-tests（静态文本转换/拒绝、常用分类和中文检索、复制/对齐事务）；Linux UI 脚本复用 project_components.py 的 NativeGui automation 和私有 Wayland 虚拟指针，不使用过时固定坐标的 designer_x11.py。命令：cmake --build build --target simple-studio simple-studio-preview studio-design-tests；ctest --test-dir build -R studio_design_commands --output-on-failure；UI脚本接受 build、output、--input-driver、--controller、--light 参数。每行输出 case ID、结果、可读状态，并保存同名 JSON/PNG；手工记录放 m51-linux.md，IME 无实际输入条件时保持51.4未通过。助手回归仅在影响助手路径时追加，既有 project_components 必跑。

完成后独立代码/验收评审，修复再复核；全部 51.x 软件和要求的 UI 项通过才勾选路线图并提交 M51，Windows 保持未验。

## 已评审的共享层补充

独立评审确认 PropertyGrid 表格当前强制按显示名排序，来源 order 无法保留。现有 set_table_view 末尾增加 preserve_source_order=false：开启时按分类稳定排序，组内保留来源顺序；默认行为不变。Studio 常用/收藏按固定来源顺序投影，只有非空搜索临时展开分类，清空搜索恢复折叠。同步公共中文注释、指南和 focused test；没有新类型或权限变化，消费方使用配套头库重新构建。
