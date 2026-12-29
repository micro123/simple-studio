# 工作台外部编辑与运行画布：Linux 验收

2026-12-29。基线：Studio `0388392`、libsimple `697ad5b0`，加本文所列的本地修正。
环境为 Linux x86_64、GCC 16 Release、软件绘制；X11 使用私有 Xvfb，原生 Wayland 使用私有 Niri。

## 结论

本轮不能判定 Linux 全部验收通过。X11 的 Lua 深色、Python 浅色核心编辑／运行流程通过，
安装版 Python 流程通过；原生 Wayland 的中央编辑／运行画布不支持，既有 7 项回归仍失败。
不以 Windows 验收记录或自动化逻辑动作代替当前 Linux 平台结果。

## 已验证

- 编辑页面和脚本在独立预览进程中，工作台源码与历史保留；缩放后的拾取能够映射选区。
- 运行模式执行真实 Lua／Python 动作，结构入口禁用，开启拾取后只选择而不执行按钮动作。
- 运行时文字和尺寸属性沿既有属性栏进入草稿，修改前后计数、输入框草稿及节点身份保持。
- 非法联合尺寸拒绝，源码不变；撤销、重做同步画面，保存前磁盘不变，保存后原文件更新。
- 绑定字段保持只读；拾取导入组件内部元素后修改并保存正确的定义文件。
- 停止恢复设计数据，工具箱新增进入历史；再次运行读取新的脚本快照。
- 终止测试自身的宿主 PID 后，工作台、草稿和历史保留；重新运行恢复当前草稿，计数从初始值开始。
- 完整安装树中重复 Python 浅色流程通过，预览宿主的框架依赖从安装树加载。
- 原生 Wayland 的 F10 独立预览 B 能显示配置中的第二组尺寸；此结果不代表中央画布可用。

## 本轮修正与复验

| 问题 | 修正与结果 |
| --- | --- |
| GCC 对 `parent-kind` 整数参数的 `add_option` 重载判定歧义 | 显式选择 `unsigned` 模板，保持命令行合同；构建通过 |
| 助手设置表单的指定初始化顺序不符合 Layout 声明 | 按声明顺序排列，保持值不变；构建通过 |
| Linux 安装遗漏 `script`、`remote`、`communication` | 补齐既有依赖清单；宿主无缺失库，安装版完整流程通过 |
| 脚本插件直接复制时保留构建树 RUNPATH | 源码联编的 Linux 插件沿正式 target 安装，使用相对安装树 RUNPATH；安装版流程通过 |
| CEF 正文隐藏等待首帧，CEF 同时暂停隐藏绘制 | 创建成功后允许正文呈现，加载占位仍到首帧完成后撤下；补充设计评审后实施，X11／Wayland 助手专项 2/2 通过 |

## 未通过项

1. **原生 Wayland 中央画布**：NativeViewHost 当前仅支持 Windows 和 X11。Ctrl+F7、F7 后停在“正在准备中央画布”，页面区域空白；未收到可用宿主，也没有明确的不支持提示。属性栏还会显示没有运行值的内部说明。本轮仅记录，不以 X11 或独立窗口代替。
2. **回归就绪合同**：4 项工作台深浅主题／96、192 DPI 用例均在组件插入等待 `dirty=1` 失败，日志显示“请等待画布更新后再编辑”。需补齐界面的就绪状态与测试等待，不能直接改断言为通过。
3. **旧坐标和状态检查**：`studio_project_x11`、`studio_design_x11`、`studio_ledger_x11` 失败。设计用例仍按旧画布位置点击，账本用例等待旧“设计”状态文字。需要逐项迁移并重新核验实际功能，当前仍记失败。

全量 CTest 首轮 44 项：32 通过、9 失败、3 跳过。修正 CEF 后单独复跑其 2 项通过，
因此已取得的逐项最终结果为 34 通过、7 失败、3 跳过；不是最终源码再次完整跑出的一轮全通过。
三个跳过项为未配置的 C++、Python、Lua 语言服务器。新增完整编辑／运行脚本在 CTest 之外单独执行。

## UI/UX 实看

实际打开了深色 Lua、浅色 Python 的编辑、运行、崩溃恢复桌面合成截图及子窗截图。
工具栏、树、属性和源码继续使用同一工作台；运行状态、属性只读和结构禁用可辨。
原生子窗在中央视口被裁剪，不覆盖属性栏；较窄视口保留页面尺寸，部分内容需滚动。
运行输入草稿与变更文字在画面上可见。部分较长属性名及底部说明在窄栏中被裁切，记录为可读性问题。
Wayland 空白画布及持续准备状态已经实看，属于验收阻塞。

原生子窗不进入父窗的软件 capture；验收脚本同时采集真实 X11 桌面合成，避免把父窗空白截图误判为实际画布。
真实 X11 键鼠专项覆盖运行按钮点击、文本全选及输入，F6 返回后通过真实 Ctrl+Shift+P 打开工作台命令面板，随后使用属性栏显式“应用”按钮完成连续文字、尺寸修改、非法值拒绝、保存及崩溃恢复。数值编辑的 Enter 快捷提交不纳入本轮通过范围。首轮精确比较焦点 XID 会把合法的文字输入接收子窗误判为失败，已改为实际快捷键路由检查，未为此改变产品焦点行为。

## 复跑

从源码根目录执行，原版 CEF SDK 按 README 配置；Python 需 Pillow，框架工具需同版构建。

```sh
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
export PYTHONPATH="$LIBSIMPLE_SOURCE/tools/automation"
export LIBSIMPLE_PLATFORM_BACKEND=x11 XMODIFIERS=@im=none LC_ALL=C.UTF-8
dbus-run-session -- xvfb-run -a -s '-screen 0 1700x1100x24 -noreset -dpi 96' \
  python3 -B tests/edit_run_automation.py build/simple-studio "$DEVTOOLS" build/latest-edit-run
dbus-run-session -- xvfb-run -a -s '-screen 0 1700x1100x24 -noreset -dpi 96' \
  python3 -B tests/edit_run_automation.py build/simple-studio "$DEVTOOLS" build/latest-edit-run-python \
  --language python --light
dbus-run-session -- xvfb-run -a -s '-screen 0 1700x1100x24 -noreset -dpi 96' \
  python3 -B tests/edit_run_automation.py build/simple-studio "$DEVTOOLS" build/latest-native-edit-run \
  --native-input
```

输出使用新的忽略目录，重跑不要复用已有变更后的测试工程。多个手动 Xvfb 用例同时执行时应分配不同显示号，
避免 `xvfb-run -a` 同时选到同一显示号；CTest 既有 GUI 用例使用资源锁。
日志和截图位于忽略的 `build/latest-*`，需要复跑生成，不随文档交付。

本轮不覆盖 Windows、独立 SDK 消费端、真实模型服务、物理多屏、真实中文 IME 候选、
任意卡死隔离或窗口专用 GPU 控件。共享内存像素画布仅完成方案讨论，尚未实施或验收。
