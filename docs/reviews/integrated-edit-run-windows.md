# 工作台外部编辑与运行画布：Windows 验收

代码基线：Studio `74d9787`、libsimple `ede2f3e2` 加本次未提交变更。
环境：Windows 11 x64、MSVC Release、Ninja、软件绘制、150% 桌面缩放；真实脚本为 Lua 与 CPython。
该结果不代表其他平台通过。

## 实现核对

独立宿主仅承载项目页面和设计输入，已移除单独的控件树、属性栏、保存栏与模式工具栏。
工作台现有中央区域、控件树、属性面板、源码、统一历史和保存入口承担全部编辑操作。
运行中结构入口禁用，运行拾取只选中；外部节点按当前摘要及准确声明范围定位源码。

源码候选在外部正常实例化验证，通过后才由 Studio 接纳；属性更新沿正式领域 setter，
控件、模型及输入草稿保留。进入编辑时明确结束运行页面与脚本，不丢 Studio 草稿。

## 验证及复跑

在配置好依赖的 Windows 开发终端运行：

```powershell
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
$env:PYTHONPATH = "$env:LIBSIMPLE_SOURCE/tools/automation"
python -X utf8 -B tests/edit_run_automation.py build/simple-studio.exe "$env:DEVTOOLS" build-windows-embed/lua
python -X utf8 -B tests/edit_run_automation.py build/simple-studio.exe "$env:DEVTOOLS" build-windows-embed/python --language python --light
cmake "-Dstudio_bin=$PWD/build" -Dstudio_i18n=1 -P cmake/InstallRuntime.cmake
```

`DEVTOOLS` 是同架构、同版 SDK 的 `simple-native-devtools` 程序；Python 需要 Pillow。
脚本自行创建测试工程和一次性应用 ID，只操作自己启动的进程和端点。
运行输出位于已忽略的构建子目录，需要复跑生成，不作为随仓库交付的文档附件。

| 项目 | 结果 |
| --- | --- |
| Studio 全量构建 | 通过 |
| Studio CTest | 17 / 17 通过，包含脚本模型、项目工具及本次运行属性边界用例 |
| libsimple 专项 CTest | `native_gui_source`、`native_gui_automation_key`、`native_gui_runtime_ui`，3 / 3 通过 |
| 公开头声明 | MSVC 消费端编译及 Clang 语法检查通过；Clang 有 3 条既有 DLL 链接声明警告 |
| Lua 深色工作台 | 通过完整编辑、运行、停止、属性及保存流程 |
| Python 浅色工作台 | 通过相同完整流程，使用随构建部署的插件、DLL 与标准库 |
| 连续属性调整 | 修改文字后再调最小高度；非法联合尺寸被拒绝，权威源码不变 |
| 新运行脚本快照 | 停止后修改脚本，再次运行读取新脚本；Lua 与 Python 同流程验证 |
| 状态与历史 | 属性修改保留运行计数、输入框草稿及节点身份；撤销重做同步画面，Ctrl+S 写入原文件 |
| 来源 | 绑定字段保持只读；拾取导入组件的静态元素，打开定义并保存到正确文件 |
| 模式与结构 | 运行禁用新增、删除和排序；停止恢复设计数据；现有工具箱可新增元素并进入统一历史 |
| 崩溃恢复 | 强制结束当前会话 PID，Studio 草稿和历史保留；重新运行从当前草稿恢复 |
| 部署闭包 | Windows 运行依赖扫描通过，插件不引用开发树路径 |

测试首次从未配置依赖的环境启动库专项时，加载器报告缺少 DLL；补齐测试进程的依赖路径后，
上述 3 项重新运行通过。未把加载失败记作测试通过。
Python 运行部署曾只包含 DLL，导致标准库启动失败；现已原样部署检测到的标准库与扩展，
项目工具和 Python 页面流程复跑通过。

## UI/UX 实看

在当前 Windows 桌面实际查看了嵌入画布与现有工作台的合成画面，并分别查看子窗截图：

- 工具栏、控件树、属性、源码沿用当前布局，未出现第二套编辑器窗口；深浅主题可读。
- 画布受中央视口裁剪，运行内容、工具栏和属性面板没有互相覆盖；缩放后拾取正确。
- 选择元素后不执行按钮逻辑；正常运行点击更新真实脚本模型。
- 编辑器焦点、文字输入、Enter 提交与错误反馈正常；F6 从嵌入页面返回工作台焦点遍历。
- 属性值错误在现有行内显示；连续写入在验证与刷新期间停用，刷新后恢复。
- 运行中结构按钮禁用，停止后恢复；选框和状态栏能说明当前选择与模式。
- 实际查看了运行文字修改、输入框草稿保留和源码已保存的状态。

原生子窗不进入父窗的离屏截图。单独的父窗 capture 中央空白不表示实际 UI 空白，
该部分通过桌面合成画面和子窗截图共同核对。没有把截图 JSON 或 `passed` 标记替代人工实看。

## 边界

项目专属 C++ 宿主保持既有独立窗口合同，尚未接入通用嵌入编辑与运行；本次没有迁移其
原生业务模块和桌面服务。组件定义内属性影响同一定义的实例；不新增跨实例覆盖推断。
任意宿主卡死时完全无等待、真实 IME 候选、多屏混合 DPI、暂停单步及非 Windows 平台未验证。
NativeViewHost 的原生窗口操作可能同步等待协作方，不能把崩溃恢复通过等同于卡死隔离通过。
