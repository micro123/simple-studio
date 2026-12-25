# M15 脚本简化与 Windows 验收（未完成）

M11～M15 以 `0d6ff9b` 的设计和 `62ee0cd`、`bc96bde`、`94a32cb`、`3c93c36`、`95a82dd` 的阶段提交为基线。

## 工具原型（M11～M15 均未验收）

- Python `Model` 支持字段自动描述、`@action`、属性写回和普通宿主使用。
- `ObservableList` 支持独立实例、增删改后的快照通知。
- 模型提供异步文件和普通服务适配器，取消和错误由宿主继续负责。
- 三文件工程静态创建入口生成 `app.json`、`Main.gui` 和脚本入口。静态检查不执行脚本。
- 设计文档明确 GUI 与普通程序复用同一脚本模型，旧 descriptor 继续作为底层输入。

## 原型检查

```powershell
python -B tests/m15_script_acceptance.py
ctest --test-dir build-m6 --output-on-failure
```

四项 Python 原型测试只覆盖工具层。M10 的安装包、实窗与发布结果不能证明新脚本可运行。

## M11 后端与计数器实测

使用 libsimple 的 bb143d92 和本次计数器变更，在 Windows x64 Release 下构建并运行。构建树采用源码联编配置，PATH 需要包含匹配插件的 Python 运行库，测试驱动需要 pywin32 与 Pillow。

~~~powershell
cmake --build build-m6 --target studio-script-examples libsimple_script_tool
python -B tests/models_win32.py build-m6
ctest --test-dir build-m6 --output-on-failure
~~~

- 独立评审指出无参定时回调、动作返回值、Lua 模块隔离及普通宿主验证缺口。已修改回调适配、签名生成和 Lua 模块环境。多模块隔离仍需专项回归。
- 两个脚本均由应用宿主加载，定时器发布 Timer ready，两次鼠标点击和一次空格键激活后计数依次为 1、2、3。
- 实看两份窗口截图，数字清晰，按钮标题居中，计时器与宿主状态分开显示。修正初版两行 Ready 难以区分的问题，复验无裁切或遮挡。画面仅覆盖当前亮色计数器。
- CTest 5/5。新建项目不再复制 Python 工具原型。两种模板都能静态插入动作并撤销。
- 无 GUI 命令行宿主分别加载 Python 和 Lua 服务模型，调用 add(7) 得到 10，错误类型被拒绝。旧描述符样例另行复测通过。

## M11 公共模型与 M12 实测

libsimple 的 77f83af3 和 Studio 的 2aa4054 增加公共 ScriptModel、ScriptModelContext 和同上下文双模块测试。
两个后端都验证了 setter 隔离、错误类型拒绝、订阅、写回、调用、停止与第二实例继续运行。

libsimple 的 01d91226 支持直接读字段和调用动作、TextBox 文本写回、批量快照及可观察列表。
工具测试与插件使用同一份 Python 源码。Windows x64 Release 复跑命令如下。

~~~powershell
cmake --build build-m6 --target studio-script-models libsimple_script_tool
ctest --test-dir build-m6 --output-on-failure
python -B tests/books_model_win32.py build-m6
~~~

CTest 7/7。账本输入框连续键入三位数字，保存为 -1234，重开后查询 SQLite 验证值。
检查浅色编辑窗、明暗主窗和深色确认窗，插入点、负数、按钮文字和行对齐正常。关闭确认窗后数据库不变。
列表复用稳定键对应的未变行，脚本与宿主之间仍按数组快照传输，未实现跨语言差量传输。

## 无窗口回归

~~~powershell
cmake --build build-m6 --target studio-offscreen-models
ctest --test-dir build-m6 -R studio_offscreen --output-on-failure
~~~

直接挂载实际 GUI 文档、脚本插件与 ScriptPresentation。在 96、144、192 DPI 分别验证 Lua 和 Python 计数器定时器、鼠标点击、空格键和文本刷新。
账本在独立临时数据目录下测试主题切换、编辑焦点、键盘定位、文本写回、保存、删除确认和恢复两条初始记录。
已检查三档渲染结果，输入框插入点、金额、按钮标题与行间距正常，未见遮挡或裁切。截图复跑生成于 build-m6/offscreen。
测试中由离屏宿主按业务状态切换页面，无法覆盖原生窗口层级、系统对话框和物理屏幕缩放。CTest 全部 10 项通过。

## M13 异步服务

配套 libsimple c15ec104。复跑 tests/books_model_win32.py 与 tests/service_win32.py，参数均为 build-m6。
Windows 系统选择器打开、保存、两种取消、中文路径及导入 3 条均通过。波形的 C++ 采样、暂停恢复、
两种语言调用原生 increment 和 Python 溢出失败诊断通过。单元测试验证等待取消及迟到句柄释放。
桌面动作等待预算为 300 秒。取消等待不证明原生工作已经停止，关闭期间的系统对话框仍需专项验证。

## M14 三文件工程

在项目中心选择 Python 或 Lua 空白模板，或运行 `python -B tools/studio_project.py new build-m6/demo python blank --apply`。
生成 Main.gui、app.json 和 model.py 或 model.lua。单窗口保留宿主标准入口，默认 Release。
check、run、design、preview 和发布共用推导的资源清单。design 与 preview 启动时生成临时预览配置，
退出时保留用户改过的配置。静态分析覆盖模板的标量字面量和公开动作，Lua 仅支持模板声明语法。
复杂项目可通过 migrate 写出显式配置。仪表盘、设置、原生及混合模板沿用完整配置。

设 STUDIO_BUILD 为构建目录。运行 `python -B tests/minimal_project_tests.py` 验证双语言事件定位、撤销、
含报错语句的静态分析及预览入口参数。CTest 10/10，包含两种模板的真实启动和迁移。安装版发布另验。

## 尚未验收

M15 其余应用迁移、安装与发布待验证。
全新 Windows 系统与 100%/200% 物理缩放未复验。
