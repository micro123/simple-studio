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

## 尚未验收

M11 已验证标量模型在两个宿主中的基本使用，尚未完成设计中的公共模型接口及全部合同测试。
M12～M15 的双向写回、集合增量、异步服务生命周期、三文件工程集成、全部应用迁移、安装和发布仍未验收。
全新 Windows 系统与 100%/200% 物理缩放未复验。
