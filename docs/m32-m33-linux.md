# M32 工作台回归与 M33 账本

2026-12-26，Arch Linux x86_64，Release。Studio 基于 `80a223d` 继续开发，联编相邻的 libsimple 源码，基于 `ae8fc418` 加入 Lua 属性写入修复。使用 Xvfb、X11 窗口与软件渲染。构建和基础依赖见 [Linux 源码联编验收](linux-source-validation.md)。以下命令在 Studio 仓库根目录执行。

## 验收记录

三种语言服务均已配置时，Studio 通过 35/35 项 CTest。随后增加交互预览像素比对，四组工作台用例均复跑通过。修正收支比例、热更新测试时序和 Lua 空数组写入后分别复跑相关用例，最后一组 8/8 通过。libsimple 的 `script_lua_tests` 通过 17 个用例、392 条断言。复跑时使用本次源码联编的共享库，避免旧构建树中其他 GUI 插件引用过期符号。

## M33 从空目录到可运行的账本

在工作台按 **Ctrl+Shift+E**，输入空目录路径，选 **Python → 账本 → 预览新项目**。核对差异，点 **应用变更**。也可以用命令行创建同一工程。省略 `--apply` 可先查看差异。

```sh
export STUDIO_BUILD="$PWD/build"
app="$HOME/StudioBooks"
python3 -B tools/studio_project.py new "$app" python ledger --apply
python3 -B tools/studio_project.py check "$app"
python3 -B tools/studio_project.py design "$app"
python3 -B tools/studio_project.py run "$app"
```

1. 在设计器按 **Shift+F9**，选中「收支账本」，按 **F6** 筛选 `FontSize`，将 24 改成 22，应用后按 **Ctrl+S**。按 **F7** 看预览，**Shift+F7** 停止。关闭后重新打开，可从 22 继续编辑。
2. 工程含主列表 `Main.gui`、编辑窗口 `Edit.gui` 和删除确认窗口 `Confirm.gui`，各自带有设计样本。用 `select "$app" page Edit.gui --apply` 选择编辑页。多窗口应用运行时保留 `app.json` 声明的主窗口和父子关系。
3. 运行后点「新增记录」，输入 `Tea,bad` 检查校验。改成 `Tea,-123` 保存，再点列表首行改成 `Tea,-122`。点「核对结余」，三笔记录的结余应为 3,000。确认删除新增行后，两笔记录的结余恢复为 3,122。
4. Python 版通过 SQLite 保存记录和主题，支持导入、导出 CSV。数据库位于 `$XDG_DATA_HOME/<applicationId>/books.sqlite`，未设置时从 `~/.local/share` 开始查找。创建时从目录路径生成应用 ID，移动或复制已生成的项目会保留 ID。同一用户下相同 ID 共用数据。验证使用独立临时数据目录。
5. 在另一空目录使用 `lua ledger` 复核新增、校验、编辑、确认删除、切换主题和核算。Lua 示例只保存本次会话的数据，不提供 SQLite 和 CSV。纯 C++ 工程不支持此模板。

### 将现有 Python 工程的一项计算移入 C++

项目中心点「添加原生模块」，确认变更，或执行以下命令。该操作创建 `native/` 和服务登记，保留已有模型、页面和应用 ID。

```sh
python3 -B tools/studio_project.py add-native "$app" --apply
```

M39 起，标准账本的 `add-native` 预览会把 `books.py` 中默认的 `Books.balance` 改为以下调用。若已定制该方法，请自行核对接入逻辑。新建 `mixed ledger` 可直接获得接入后的版本。

```python
async def balance(self, amounts):
    return await self.call_service("counter.math", "balance", amounts)
```

核对按钮读取同一份有符号整数序列。C++ 在 `native/service.cpp` 内检查 64 位有符号累加是否溢出。计时从取数后开始，到脚本收到结果结束，包含混合版创建服务、传参和异步返回的开销。一次三笔记录的实测，Python 为 0.006 ms，混合版为 4.364 ms，结果均为 3,000。该样本适合保留 Python 求和。此测量不能推断大批量计算的性能。

### 自动化证据

| 用例 | 验证内容 |
| --- | --- |
| [studio_ledger_x11](../tests/ledger_x11.py) | 在含中文与空格的空目录通过项目中心创建工程，检查预览阶段未写盘。设计器两次改字号、保存、预览，选择子页面后运行。Python 与 Lua 操作实际窗口，在同一 Python 工程添加原生模块后复跑。分别移走插件和声明未注册服务，要求宿主失败并指出插件文件名或服务名 |
| [studio_live_x11](../tests/m4_x11.py) | 创建 Python 账本，回读 SQLite，核对取消编辑、取消和确认删除、主题保存及退出重开 |
| [studio_regression_x11](../tests/m5_cases.py) | 在临时生成的账本中注入保存异常，确认校验和异常均不写入，分别跳回 Edit.gui 的保存绑定和 books.py 的抛错行，再提交有效记录 |

### 界面和空列表检查

收支比例条用实际收入和支出作为两段的布局权重。原先按 20 个字符取整，3,200 元收入和 78 元支出会把支出显示为零。实看 Python 浅色窗口与 Lua 深色窗口，主列表、三项金额、明暗切换和底部操作均可见。自动化用例核对小额支出的像素和编辑后的增长。

Lua 删除最后一行时，脚本中的记录已经清空，宿主之前因无法判断空表类型而拒绝整批属性，列表仍显示旧行。libsimple Lua 后端现按已声明的属性类型转换单项和批量写入。更新框架源码后请一起重建脚本插件及宿主。复验覆盖列表清空、收支为零和重新新增一笔支出。未声明类型的空表仍会被拒绝。

## M32 Linux 工作台回归

[工作台测试](../tests/workbench_x11.py)使用快捷键、命令名和窗口几何信息。项目中心的按钮和设计器的主题入口仍需按界面位置点击。四组用例交叉覆盖 96、192 DPI 和深、浅主题。

- 从命令面板查找项目并核对 UTF-8 字节位置，返回、快速打开、固定、拆分、保存预设。重开工作区并应用预设，比对布局和固定文档。
- 分别从项目组件和控件库插入内容，保存后核对源码，撤销后逐字节回读。
- 在交互预览中比较空列表、长文本、50 行列表、加载和失败五种画面，恢复样本后与初始画面逐像素一致，工程原文件保持不变。
- 通过正则捕获组一次替换两个页面的字号，核对预览未写盘、应用后两个文件的内容和整体撤销结果。

[语言服务测试](../tests/language_server_x11.py)按语言读取本地可执行文件的绝对路径。未设置的语言以返回码 77 逐项标为跳过。已配置的服务须完成 Ctrl+J 补全、保存、F12 跨文件跳转及目标插入位置回读。可按需配置其中任意项。

```sh
export STUDIO_CLANGD="$(command -v clangd)"
export STUDIO_PYRIGHT="$(command -v pyright-langserver)"
export STUDIO_LUA_LS="$(command -v lua-language-server)"
ctest --test-dir build -R 'studio_(workbench_x11|language_server_x11|ledger_x11)' --output-on-failure
ctest --test-dir build -j3 --output-on-failure
```

本轮不覆盖原生 Wayland 桌面交互、物理显示器、Windows、独立 SDK、安装包和 ARM64。原生会话的后续结果见 [M34 Wayland 验收](m34-wayland.md)。
