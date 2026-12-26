# M4 项目、源码和实时预览

本轮基于 Studio `4a20105` 与 libsimple `6daa7304` 后的工作树，在 Linux X11 使用相邻仓库源码联编。Studio 通过公开的 NativeGui 源码、控件、预览和脚本接口工作。通用宿主与桌面服务在 libsimple 中实现。未验证 Windows、原生 Wayland、安装版或独立 SDK。

## 构建和启动

在 Studio 仓库根目录执行。构建依赖沿用 [M3](m3-validation.md)，另需 Python 3、SQLite 支持和 Ninja。测试使用 Xvfb、xdotool、xclip 和支持 XCB 的 Pillow。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
python3 -B tools/studio_project.py center
```

其他构建目录需为命令行工具设置 `STUDIO_BUILD`。在工作台按 **Ctrl+Shift+E** 或选「文件 → 高级源码工具」打开同一窗口。先保存现有草稿。输入空目录路径，选语言与模板，点击「预览新项目」，确认差异后「应用变更」。已有目录用「打开目录」，「最近项目」列出近期路径。项目中心本身使用随 Studio 提供的 Python 模型和 NativeGui 页面。打开目录、检查配置和模拟预览均不导入项目脚本。只对可信项目启动构建、业务或自定义宿主。

## S19 源码和事件

- 在工作台通过大纲选择符号，F12 查定义、Alt+B 返回。F8 诊断和 Ctrl+J 上下文补全见 [S7](s7-editing.md)。属性候选会显示类型。项目中心右侧输入 `search 文字`、`references Heading`、`rename Heading Caption` 或 `replace 旧文字 新文字`。含空格的参数加引号。
- 重命名用正式解析器返回的 UTF-8 范围和导入关系匹配类型引用。遇到歧义、同名定义、内建类型或文件版本变化时拒绝写入。普通文本替换会包含字符串和注释。格式化只调整行首缩进，快速修复一次移除一条可识别的无效字面量声明。应用前均可检查差异。
- 在设计器选中具名静态 Button，选中属性后打开「绑定 → 新建脚本命令」。也可在项目中心输入 `event Another refresh`。检查 Click、模拟命令及脚本三处修改，然后应用。编辑器定位到方法体，Ctrl+J 补全当前文件中匹配的首个成员，F12 跳到定义，Ctrl+S 保存。未保存时连续两次 Ctrl+Shift+Q 放弃草稿。
- 事件生成针对模板的 Python 单服务类与静态 methods 列表、Lua 的 methods 表与 return self。高亮、成员导航采用轻量词法识别，动态构造的命令需自行编写。项目中心可以整体撤销最近一次修改，脚本已另存或页面已改变时先处理冲突。回到原工作台按 F5 重读磁盘版本。

## S20 项目和模板

命令行支持交互式 `wizard DIR`，也可按以下步骤创建混合项目。对会改源码的操作，省略 `--apply` 只显示差异。命令行每次执行均重新读取文件，项目中心保留预览时的版本直至应用。

```sh
app="$HOME/StudioScope"
python3 -B tools/studio_project.py new "$app" mixed dashboard --apply
python3 -B tools/studio_project.py check "$app"
python3 -B tools/studio_project.py design "$app"
python3 -B tools/studio_project.py preview "$app"
python3 -B tools/studio_project.py run "$app"
python3 -B tools/studio_project.py select "$app" page Settings.gui --apply
python3 -B tools/studio_project.py select "$app" configuration Debug --apply
python3 -B tools/studio_project.py build "$app"
python3 -B "$app/tests/check.py"
```

| 选择 | 作用 |
| --- | --- |
| python、lua | 空白、设置页、仪表盘和账本分别使用 blank、settings、dashboard、ledger。脚本由预构建宿主运行，无需构建应用 |
| native | C++ 入口和页面，CMake 在单独的 build-Release 或 build-Debug 下构建 |
| mixed | 仪表盘使用 Lua 和 C++ 显示波形，空白与设置页使用 Lua 计数器。[账本](m32-m33-linux.md)使用 Python 和 C++ 核对结余 |
| split-balance | 将标准 Python 账本的默认结余方法拆到 balance.py，更新调用与资源登记。保留已有文件和定制计算。可整体撤销 |
| add-native | 为已有脚本工程生成 native/、插件目标和服务登记，标准 Python 账本的默认结余方法同时接入服务，其他模型保持原样。页面与测试保留 |
| migrate | 从已有 app.json 和资源清单建立 studio.json，或升级版本 0 配置。保留已选配置和带预览描述的页面 |
| select | 设置 page、configuration、target、sdk、host、preview_host。目标为 application、design 或 preview。sdk 默认 source，自定义控件由受信任的 preview_host 注册 |

项目内的 `studio.json` 保留选择，工作区按入口和预览宿主分开保存。最近目录和命令行单次撤销记录保存在 `$XDG_STATE_HOME/simple-studio`，默认使用 `~/.local/state/simple-studio`。撤销记录含受影响文件内容，执行 `python3 -B tools/studio_project.py undo "$app" --apply` 前仍会核对版本。新建项目的模型和业务放在同一个脚本中，清单、装配、资源映射与测试分开维护。

混合目标使用 `simple_add_plugin`，通过源码构建树导出的目标位置链接。C++ 每批计算 32 个采样值，Lua 负责启停、峰值与均值，页面绑定数组并显示波形。脚本或页面变化时 Ninja 复用插件，修改算法才重编。运行使用临时副本，显式重启加载新代码。构建失败不会回退旧模块。高频数据直接送入原生图表、性能比较及独立发布留给后续阶段。

## S21 预览和运行

F7 启动独立预览，编辑停顿约 280 ms 后发送当前入口和导入的草稿快照。成功呈现后才推进画面版本。兼容变化通过 UiHost 复用原控件，尽量保留输入、焦点、滚动和选区。窗口切换时控件自身的失焦行为仍然生效。结构变化或资源替换可能重新挂载，不能保证所有瞬时状态都保留。语法错误与无效主题保留旧画面。导入关系改变后保存并按 F5 重建项目索引。预览配置、字体、图片或自定义宿主变化时可能重启进程。Shift+F7 关闭预览。

运行目标默认读取已保存文件。项目中心再次点击「运行」会停止原业务进程并重新启动，加载错误可在输出区查看。编辑、保存、恢复草稿不会自动运行脚本。要让运行中的应用接受页面更新，需主动启动目录宿主并保留授权文件。以下命令使用一个新的纯脚本目录。

```sh
host=build/_deps/libsimple/tools/simple-app-host/simple-app-host
app="$HOME/StudioLive"
python3 -B tools/studio_project.py new "$app" python blank --apply
touch "$app/.studio-live"
"$host" "$app" --watch-pages --backend x11 --renderer software
```

在另一终端删除该目录的 `.studio-live` 即撤销授权。重建文件后需重启应用。混合应用的默认运行命令使用临时目录，不开启此功能。

## 记账应用和验收

```sh
build/_deps/libsimple/tools/simple-app-host/simple-app-host examples/books --backend x11 --renderer software
ctest --test-dir build -R 'studio_(project_tools|live_x11)$' --output-on-failure
```

[记账应用](../examples/books/Main.gui)使用 Python 和 SQLite。点击记录打开编辑窗口，输入「分类, 金额」，支出填负整数。取消会丢弃草稿。删除需要确认。提交后列表和收支占比更新一次。数据保存在 `$XDG_DATA_HOME/studio.books/books.sqlite`，默认位于 `~/.local/share`。主题默认随数据库保存，另可传入 `--preferences FILE` 读写主题文本。CSV 使用 category,amount 表头，导入先校验整批，再在事务中追加。

- [项目测试](../tests/m4_projects.py)覆盖 12 种组合的创建和页面解析、配置迁移、引用重命名、冲突阻断、整体撤销、两种语言事件生成、增加模块以及记账持久化。CSV 回调核对了导出、追加和错误行回滚。
- [X11 测试](../tests/m4_x11.py)核对真实窗口的脚本定位与保存、事件撤销、错误恢复、主题像素、自定义宿主进程切换、授权撤销、子窗口编辑和取消、删除确认、主题恢复，以及生成工程的构建与运行。编译测试覆盖原生 Release 与 Debug、Python 加模块、Lua 混合波形和增量构建。
- Xvfb 下未对真实桌面文件选择器的打开与保存交互做人工验收。测试使用临时数据库和工程，不读取日常账本。安装和设备发布另行验证。

### 本轮复核记录

Linux X11 Release 源码联编全套 17 项 CTest 通过。迁移早期只收集启动窗口，复跑时发现第二入口丢失，现已把资源清单内带预览描述的入口纳入迁移。工作台快捷键启动项目中心时使用实际可执行文件目录，避免把虚拟文件系统的根路径误当构建目录。

在私有 X11 显示中查看了项目中心、长差异、脚本编辑器、记账主窗和编辑窗、明暗主题及混合仪表盘。差异区约束高度后可滚动，应用和撤销按钮仍可见。脚本编辑器显示生成的方法体与光标，保存后可核对磁盘内容。波形柱共用底线，点击暂停后画面稳定。主题测试在损坏的 JSON 下保持旧色，修复后同一窗口从红色变为蓝色。兼容刷新时在输入框中选中最后一个字符，刷新后输入新字符并通过剪贴板核对替换结果。
