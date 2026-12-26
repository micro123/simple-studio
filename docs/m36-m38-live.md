# M36–M38 项目模块、多窗口与账本草稿联调

2026-12-26，Linux x86_64 源码联编。以 Studio `05fed42` 和 libsimple `fb42c51d` 为起点，两边均需包含本轮变更。按 [Linux 构建说明](linux-source-validation.md)重建宿主、Python 插件与工作台。只在可信的开发项目和测试数据上使用。临时目录隔离了版本文件，脚本仍具有开发用户的权限。

## M36 从三文件计数器开始

在 Studio 根目录执行。把 `python` 换成 `lua` 即可试用另一种语言。

```sh
app=$(mktemp -d)
python3 -B tools/studio_project.py new "$app" python blank --apply
python3 -B tools/studio_project.py split-rules "$app" --apply
python3 -B tools/studio_project.py center "$app"
```

`split-rules` 只接受未改动的空白计数器入口，已有同名文件也会阻止写入。省略 `--apply` 可先看变更。保留三文件结构的工程可以直接运行。拆分后入口调用 `rules`，再从 `step` 读取增量，项目工具会登记资源。

1. 点击「脚本联调」，等 v1 生效，点击 Increment 得到 1。
2. 只改 `step.py` 中的 `STEP = 1` 或 `step.lua` 中的 `return 1`，将 1 改为 5。等 v2 生效再点一次，结果为 6。
3. 写入语法错误并保存，确认面板指向末级文件。此时仍可用原动作加到 11。删除该文件会显示同步失败，继续点击得到 16。恢复文件并改为加 3，连同入口一起保存，下次点击得到 19。

项目中心一次发布清单内的页面和当前语言的脚本，宿主按同一个快照加载。Python 用 `from .rules import increment` 这样的项目相对导入，每代入口有独立的包名。Lua 使用字面量 `require("rules")`，每个候选实例独立加载。优先使用同目录、已登记的源文件。对显式动态加载、未登记的依赖、Python 外部包及清单或启动配置修改，面板提示重启。静态检查只识别常见写法，不能推断任意运行时导入。普通脚本的状态迁移范围仍见 [M35](m35-live.md)。

## M37 在原窗口里修改页面

```sh
app=$(mktemp -d)
python3 -B tools/studio_project.py new "$app" python ledger --apply
python3 -B tools/studio_project.py center "$app"
```

启动联调，切到深色主题，点新增，在编辑窗输入 `Lunch,-28`。改 `Edit.gui` 的提示文字，再给 `Notice.gui` 的消息行设置背景色。主窗与编辑窗共享该组件。编辑框继续保留内容、选区和焦点。隐藏的确认窗保持隐藏，重新打开时使用最新成功的页面。

宿主在原模型上检查全部窗口的页面、组件和绑定。将编辑页的 `script.paper` 暂时改成不存在的 `script.missing`，再修改主窗标题。两次保存都应保留旧标题，修复绑定后一起更新。所有可见窗口都呈现后才报告生效。调整窗口数量、归属、启动参数或资源清单需重启。

## M38 试用新规则并保留草稿

账本通过 `app.json` 的 `script.live` 指定规则文件、草稿框 `Draft` 和删除确认状态 `confirm`。入口、窗口与数据库连接留在原会话。更新规则时不重新执行 `on_start`。规则文件应只做同步、无外部写入的计算，避免耗时操作。宿主不会回滚脚本已经产生的外部副作用。

- 把 `rules.py` 或 `rules.lua` 中金额长度限制从 9 改为 2。保存草稿时 `-28` 应被拒绝。恢复限制，再点保存，只新增一条。编辑该行时改动规则再取消，原记录不变。
- Python 根据 SQLite 已提交记录重新统计，核对编辑主键。Lua 复制记录和稳定主键，检查恢复结果，保留当前会话内的新增行和编辑目标。Lua 退出后不保存记录。
- 组合输入、文件选择、导入导出、核算或删除确认未结束时，等待操作完成或取消，再处理最新完整版本。更新不会确认删除或重放业务命令。
- 修改入口、生命周期、数据库结构或不兼容的状态约定时，先处理原有业务状态再显式重启。项目中心提供「另存草稿并重启」「放弃并重启」「取消」。另存将项目、窗口、记录主键和输入文本写入 `$XDG_STATE_HOME/simple-studio/drafts/<会话>.json`，默认位于 `~/.local/state` 下。界面显示保存路径。文件是明文备份，需要时手工取回，不会自动写入数据库或恢复整个 Lua 会话。撤销联调授权后无法再从宿主读取草稿，请先在应用窗口内处理。

## Linux 验收与复跑

本轮选跑的 Studio 相关 CTest 共 21 项，全部通过，包含下方用例和模型、离屏、工作台、设计命令等回归。libsimple 的 Wayland 平台测试通过 9 项，文本测试通过 32 项。GCC 和 Clang 分别检查了文本服务头文件。

在 960 × 650 的项目中心查看了深浅两种主题下的重启界面。入口变动时，文件列显示 `books.py` 或 `books.lua`，原因和三个操作各有独立空间。实际点击了取消、另存和放弃，检查了编辑框键盘选区及焦点。独立 Wayland 会话曾出现中文方框，启用 Linux 系统字体回退后复看 150% 编辑窗，标题、提示、输入法候选和按钮均能读清。主窗和编辑窗共用输入席位，组合输入由当前焦点窗口接收。

```sh
cmake --build build --parallel 5
ctest --test-dir build --output-on-failure \
  -R '^studio_(project_tools|live_x11|live_center_x11|live_projects_x11|ledger_x11|regression_x11)$'
ctest --test-dir build --output-on-failure -R '^studio_desktop_wayland$'
```

- [X11 项目联调](../tests/live_projects.py)使用独立 Xvfb、临时数据目录和实际键鼠操作。检查两种语言的普通宿主加载、末级模块错误和替换、窗口标识、像素、焦点、草稿和重启选择。SQLite 触发器核对一次新增、一次修改，无额外删除。延迟核算中连续改两次规则，只执行一次核算。
- [模型回归](../tests/m4_projects.py)检查原连接、汇总重算、记录消失与统计类型错误。另有脚本加载、恢复和页面绑定失败后的修复用例。
- [Wayland 复跑](m34-wayland.md#复跑)需另行配置输入驱动与会话依赖。[桌面用例](../tests/desktop_wayland.py)把编辑窗移至 150% 输出，在 Fcitx5 拼音组合期间改页，提交「你好」后检查刷新和复制。GTK Portal 取消、导出与导入期间更新规则，核对实际文件和数据库。使用独立 Sway 虚拟输出，物理多屏和其他平台未在本轮验收。

混合项目里的 C++ 服务构建和重启见 [M39](m39-windows.md)，Windows 账本开发流程见 [M40](m40-windows.md)。
