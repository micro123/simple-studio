# M3 绑定、宿主与共享主题

本轮使用 Linux X11、相邻的 libsimple 源码和软件渲染。S16 选区编辑见[属性面板](s16-properties.md)。安装版、Windows、原生 Wayland、持久化及发布包单独验收。

## 构建和运行

在 Studio 仓库执行下列命令。需要可嵌入的 CPython 开发库，X11 测试还使用 Xvfb、xdotool、ImageMagick 及带 XCB 的 Pillow。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
host=build/_deps/libsimple/tools/simple-app-host/simple-app-host
python3 -B tools/run_example.py "$host" lua
python3 -B tools/run_example.py "$host" python
python3 -B tools/run_example.py "$host" mixed --plugin build/studio.counter.math-1.0.0.lsplugin
python3 -B tools/run_example.py "$host" ledger --theme light --language zh-CN
python3 -B tools/run_example.py "$host" ledger --theme dark --page Edit
```

运行助手只在临时副本调整清单，退出清理。也可直接运行 `"$host" examples/ledger --backend x11 --renderer software`。业务数据驻内存，重启恢复初始两条记录。中英文设置作用于页面资源，示例业务记录和运行状态保留英文。

## 通用宿主

[计数器](../examples/counter/Main.gui)共享页面和装配。选择 Lua 或 Python 后，宿主从应用挂载加载服务模块。定时器更新阶段文字，点击按钮更新计数。空的启动装配仅验证宿主生命周期。服务实例通过 ScriptRuntime 异步初始化，ScriptPresentation 向主线程交付，ScriptUiModel 提供属性、列表和动作。原生装配模型继续使用窗口 models 映射。声明动态脚本类型的 Assembly 需要异步构建，当前 GUI 清单采用独立的服务脚本入口，未扩展 Assembly 的同步构建协议。

混合例通过 module 加载[计算插件](../examples/counter/increment.cpp)，以 libsimple.script.native 扩展点注册 counter.math，在 script.services 显式选择同名工厂。Lua 使用 host.native 创建、调用，在完成回调写回 count。调用失败或插件缺失可从宿主诊断区分。只运行可信项目，脚本运行时没有进程隔离。

[记账样例](../examples/ledger/Main.gui)使用 script.items 将 rows 投影为带 key 和 title 的记录。点击行按身份选中，金额框回车才提交。输入 abc 时保留草稿和旧列表，改为 -245 后同步刷新。未声明 Changed 的 TextBox 由控件保护草稿，EditCompleted 的 arg0 是回车当时的文本快照。刷新和错误查询使用脚本定时器模拟异步完成，等待期间可取消或关窗。不会启动数据库。多窗口、数据库和正式应用脚手架属于 M4。

## 设计器

```sh
build/simple-studio --project examples/ledger --entry Main.gui
```

1. 按 Shift+F9 进入设计模式。选中标题，按 F6 搜索 Text，点属性页顶端的「绑定」。可搜索 script.message 生成单向绑定，或选中按钮后搜索 query 配置 Click。Ctrl+Z 撤销本次变更。
2. 打开 Edit.gui，选择 Amount 的 Text。可用双向输入时或回车确认。逐次输入时模型应及时接纳显示原文，带业务校验的字段建议使用回车确认。切为单向时只移除可识别的配套写回，手工编写的复合输入逻辑留给源码编辑。
3. 数据来自同名 .preview.json。bindings.fields 声明 model 或 script 根下的字段路径、type、writable、setter 和 constraint。约束用于展示，实际校验归业务模型。bindings.commands 声明参数类型数组，root 选择命令模型，默认 script。首版自动生成文本、数值和布尔读取、文本写回、零参数点击及单文本参数确认。其他签名或不兼容项保留提示。脚本嵌套字段按完整路径读取模拟资源。脚本未发布的成员需要补充描述。
4. 「绑定」菜单可切换空列表和多项模拟数据。「主题」切换语言、明暗色板，并编辑两页共享的颜色、字体与间距。应用立即保存主题文件，重置放弃尚未应用的输入。主题保存独立于 .gui 撤销栈。主题清单的 pages 列出反查范围，assets 将图片、字体或图标映射到项目内文件。可重定向已有条目。缺失和可能未使用项保留供人工复核，不自动删文件。动态引用不计作确定的静态引用。
5. 画布属性可定位绑定声明。授权连接的运行时检查器在「声明位置」显示属性、行列、累计求值次数、错误类别及草稿阻塞。刷新快照可观察变化。未接入自动化端点的普通宿主没有远程观察权限。诊断不传输业务值。

## 复跑与检查

Linux X11 Release 源码联编的 Studio 回归共 15 项，全部通过。两种脚本后端均已启用。

```sh
python3 -B tools/preview_theme.py build/simple-studio examples/ledger/theme.json build/ledger-review
```

输出目录须为新目录。每个页面按宽窄、中英文、明暗、空列表和多项数据出图。summary.json 汇总超宽、裁切、绑定和资源问题，各组 report.json 保留声明位置及图像名。checks 用同帧布局信息检查文字，check_bounds 覆盖重复模板内指定名称的全部控件。

- studio_design_x11 在删除业务模块的项目副本中配置绑定、事件、方向、撤销和主题保存。绑定用例在 96 DPI 深色和 192 DPI 浅色下均已复跑。事件测试检查保存后的按钮声明，再撤销并保存，与原始页面逐字节比对。studio_source_navigation 检查运行时绑定位置。
- studio_script_x11 驱动实际窗口，检查两种脚本及混合模式的点击、重启与启动失败，覆盖无效输入、更正、集合变化、筛选、取消、失败及查询中关窗。
- studio_theme_x11 在删除业务模块后生成 32 张图。负例注入缺失文件、超长译文和超宽模板列，必须报告三类问题。实际复核了窄屏长分类项的滚动和右侧删除按钮、明暗配色、中英文标题、编辑页校验提示和空列表。
- 框架的文本确认和回车语义用例通过 111 个断言，覆盖主键盘回车、小键盘回车、组合输入及按键重复。脚本模型测试通过 63 个断言，覆盖脚本模型、检查器和呈现会话。以下命令在 libsimple 仓库使用已构建的测试程序复跑，显式指定 X11 后端。

```sh
LIBSIMPLE_PLATFORM_BACKEND=x11 xvfb-run -a build-any-gui/bin/native_gui_control_tests 'Both Enter keys*,Native text confirmation*'
LIBSIMPLE_PLATFORM_BACKEND=x11 xvfb-run -a build-any-gui/bin/native_gui_script_model_tests
```
