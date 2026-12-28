# S2 项目预览

基于 Studio `ac704b0` 和 libsimple `6cb8796a`，在 Windows x64、MSVC Release、Ninja、软件绘制下验证。本阶段覆盖一个真实注册的项目控件和失败恢复。D5 批量预览与像素比较继续使用原有 `--preview` 命令。

当前通用宿主已接入中央编辑与运行画布：F7 在工作台中央运行，Ctrl+F7 编辑，Shift+F7 返回编辑；
运行属性调整可进入现有草稿与保存。详见[当前合同](isolated-edit-run-design.md)。
下文保留 S2 独立预览、自定义宿主及历史验证的说明，F10 和专属宿主仍沿独立预览合同。

## 从工作台到预览

所选入口组件直接静态声明 `TitleBar` 时，宿主启用无系统标题栏的可调大小窗口，标题和系统按钮由页面提供。仅在子组件或条件分支中出现的标题栏不参与此判断。可用[工作台页面](workbench.md)复跑。

1. 打开项目，按 F7。默认启动 Studio 同目录的 `simple-studio-preview`。如果命令行通过 `--preview-host` 显式指定项目宿主，则启动该程序。相对程序路径从启动 Studio 的目录解析。浏览和编辑不会启动预览。
2. 打开哪个页签都预览指定入口。工作台将当前索引中的每份源码按项目相对路径写入唯一临时目录，包含多份未保存草稿。没有调用保存接口。输入法组合未结束、语法错误或导入集合发生变化时暂缓预览。新增或移除依赖后先保存并按 F5 重建索引。
3. 宿主通过 `UiDocument::load` 和 `freeze_imports` 在快照内固定导入。资源目录仍指向项目根目录。首帧呈现后工作台移除临时源码，并在状态栏给出组件、尺寸、语言和字体。若启动过程中失败，工作台回收子进程和临时目录。工作台自身在启动阶段被强制终止时可能留下系统临时目录。
4. 继续编辑会显示更新提示。再次按 F7 会先结束旧预览，再从当前编辑状态启动新进程。每次启动重新读取预览配置、初始化模型。窗口关闭、Shift+F7、停止按钮和工作台正常退出均结束该次预览。预览中的交互不会写回源码。
5. 启动错误、挂载失败、异常退出和 10 秒内未显示首帧会在工作台报告。修复后按 F7 重试。带源码位置的挂载错误显示相对文件名和行列。F5 重读成功或确认放弃草稿时结束旧预览。

## 项目配置

入口同目录的同名 `.preview.json` 为可选文件。例如 `Main.gui` 使用 [Main.preview.json](../examples/preview-project/Main.preview.json)。文件最多 128 KiB。预览设置、资源和模型校验复用 NativeDesigner 的 `parse_preview_settings` 与 `make_preview_context`。

| 字段 | 用法 |
| --- | --- |
| `component` | 默认使用入口唯一组件。有多个组件时默认选择 Main |
| `width`、`height` | 客户区宽高，128 到 4096 的整数 dp，默认 760 × 600 |
| `font_family`、`font_size` | 默认 sans-serif、16 dp。系统按首选族匹配，字号范围 6 到 72 |
| `font_file`、`face_index` | 可选的项目根目录相对字体文件和字体集合面索引，索引默认 0。文件优先于系统匹配，按指定族名登记 |
| `language`、`dark` | 默认 en、浅色。工作台的 `--light` 不覆盖项目主题 |
| `resources` | 标量资源字典，最多 64 项。框架提供 asset_root 和缺省背景 |
| `sample` | 有此项时创建独立的 model，支持 name、value、count、expanded、enabled、error 以及带唯一 key 和 title 的 items。省略时不创建模拟模型 |

## 自定义控件

参考 [示例宿主](../examples/preview-project/host.cpp) 和 [入口声明](../preview_host/preview_host.hpp)。在源码联编工程中链接 `studio-preview-host`，由项目自己的 main 调用 `StudioPreview::run(argc, argv, configure)`。在 configure 中通过 StudioPreview::Page 取得本次窗口、已校验的设置、主题和组件名，注册控件工厂、字体、业务模型和资源。需要选择列表或滚动外框时可另传第四个参数 wrap。它接收已实例化页面的所有权，返回包含该页的窗口根控件。两次回调都在预览线程执行，不能跨进程借用应用对象。项目也可以在已提供 libsimple::native_gui 和 nlohmann_json::nlohmann_json 的 CMake 工程中单独 add_subdirectory 引入 preview_host，不需要重新构建工作台。使用框架现有的类型注册批次及公开 NativeGui 工厂。示例的 LevelStrip 继承 Slider，重用数值域、指针和键盘逻辑，绘制 24 格刻度。

宿主在自己的进程中完成注册。工作台使用 `SubProcess` 传递结构化参数，用 Runtime 定时器检查消息和退出状态。标准输出由宿主共用代码发送 CONTROL、READY 和 ERROR，项目日志应使用标准错误。首帧成功后，工作台根据宿主新增的控件目录更新静态提示，保留该目录直到重读项目或收到新目录。工作台不加载项目 DLL。独立进程可隔离预览崩溃，仍拥有当前用户权限，必须信任显式指定的程序。

## Windows 复跑与结果

按 README 配置源码联编构建目录。交互测试需要 Windows 桌面、Python 和 pywin32。脚本在构建目录创建临时项目，测试字体仅在复跑时复制到该目录，结束时清理。

```powershell
cmake --build build-s1 --target simple-studio studio-level-preview studio-source-target studio-project-tests studio-layout-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_navigation_win32.py build-s1/simple-studio.exe
python -B tests/project_preview_win32.py build-s1/simple-studio.exe ../libsimple/tests/fixtures/fonts/LatoLatin-Regular.ttf
./build-s1/simple-studio.exe --project examples/preview-project --entry Main.gui --preview-host ./build-s1/studio-level-preview.exe --verbose
```

- Studio CTest 两项通过。S1 工作台导航、双草稿、外部修改冲突和运行时检查器脚本通过。交互测试在可见桌面运行，避免在测试窗口中手动输入。另验证越界入口、越界导入、越界字体和非法宽度均报错且不发送就绪消息。
- 默认宿主预览普通页面成功。用默认宿主打开电平示例，返回 Meter.gui 第 2 行第 5 列未知控件。临时副本改为 Slider 并刷新后重试成功。独立项目宿主可直接显示 LevelStrip，静态待核对项从 1 降至 0。
- 删除草稿中自定义类型的末字母，预览正确报告 LevelStri。撤销后可重启。测试另用非法样例触发校验失败，再以项目字体和 560 dp 宽度重新启动。确认首帧后临时源码已移除。结束脚本启动的预览子进程，工作台报告退出码 37，F7 启动新进程。两份草稿仍可独立撤销，磁盘原文逐字节一致。停止按钮、单独关窗和退出工作台都完成回收。
- UI/UX 验收覆盖 Windows 150% 缩放、深浅主题、1080 × 740 和 920 × 560 dp 工作台。检查提示行、按钮对齐、启用状态、焦点、鼠标命中、长行裁切和关闭确认。修正最小宽度下工具栏末端裁切。520 × 288 dp 预览按样例值 67 显示 16 格，点击后显示 4 格，再按方向键显示 7 格。缩窄到约 389 dp 后标题、控件和提示仍可见。无新增图标或遮罩。
- 本轮只验证 Windows 源码联编及示例项目。未接入播放器服务或 MusicRange，未验证其他平台、安装包和独立 SDK。

## M29 设计数据

选中画布节点后，点左栏数据库图标或按 Ctrl+Alt+D。按入口配置列出字段、动作和可用场景。字段与动作可进入带筛选的绑定或事件列表。空列表、长标题、50 行、加载中和读取失败仅作用于画布与下次从主题面板按画布启动的内置预览。F7 和业务进程仍用原配置。

项目工具可导入 UTF-8 JSON 数组或含 key、title 两列的 CSV。两列均为字符串，key 非空且唯一。先检查差异，再加 --apply 写入。用 undo 撤销，工作台按 F5 重读。

~~~powershell
python -B tools/studio_project.py sample examples/ledger rows.csv --page Main.gui
python -B tests/data_win32.py build-m6/simple-studio.exe
~~~

Windows 11、150% 实窗检查了面板输入焦点、图标命中、候选列表、长标题与删除按钮间距、滚动数据和恢复。六次键盘选取后原文件未变。短窗口左栏可滚动。项目工具测试覆盖 CSV 引号、中文、撤销和 JSON 重复键。尚无可视化字段定义编辑器。

## M31 Windows 内置预览热更新

以 Studio 9955b35 加本阶段改动、libsimple 753ccb9d 为基线。预览宿主读取 update 标记后先关闭文件再删除。修复前 Windows 在第一次更新时报告文件被占用，画面停留在 v1。现有 UiHost 刷新路径负责相容源码变更与控件保留。仅资源字典或语言表变化时，用同一宿主重新挂载页面。配置解析失败时保留原画面，修复后继续更新。窗口尺寸、样本模型、字体等启动参数改变仍需重启。外部宿主仍按原有契约重启，内置预览不执行脚本。资源重新挂载不承诺保留输入状态。

Windows 11、150% 运行以下命令。测试在独立目录生成页面和配置，检查预览窗口和进程身份、错误恢复、像素、源码修改及撤销、尺寸重启。

~~~powershell
python -B tests/live_win32.py build-m6/simple-studio.exe
ctest --test-dir build-m6 --output-on-failure
~~~

实看标题色块从 #174347 切换至 #343068，白色文字可读，工作台状态栏中的源码版本、画面版本、更新方式及耗时完整。一次复测中资源更新 399 ms，源码空格编辑 446 ms，撤销 388 ms。计时从工作台观察到最后一次变更到收到宿主呈现回执，包含 280 ms 合并等待和进程轮询。该数据只描述此用例。宽度从 440 改到 500 dp 后确认进程更换。Studio CTest 11 项通过。

### 设计模型编辑与控件生成

从设计数据面板的“编辑模型字段和动作”进入项目与源码窗口。填入名称、样本，点文本、数字或布尔预览字段差异。动作的参数类型用逗号分隔，空值代表零参数。可查看或删除描述。应用、整体撤销共用项目事务。只编辑当前页面的预览描述，业务脚本须提供对应字段和动作。回到工作台按 F5 后选中容器，从设计数据生成单向显示、已有字符串写回命令的输入框、零参命令按钮。每次生成是一条源码撤销。

Windows 11、150% 实跑 `python -B tests/schema_win32.py build-m6 $env:STUDIO_PYTHON_HOME/python.exe`。实看名称和样本输入、变更预览、应用与撤销，确认快速输入完整写入。使用账本副本生成输入框及按钮，检查控件树、源码定位、保存与一次撤销。项目工具测试覆盖命令参数和错误样本。

### 保留输入的资源刷新与脚本联调

后续实现更新了上面的资源刷新行为。内置预览在所有 GUI 文档摘要未变时，先实例化候选验证资源，再替换当前资源快照。保留原控件、未提交文字和选区。源码及资源同时变化仍可能重新挂载。实窗先输入 Live preview 123，再损坏及修复配置，确认背景改变且输入仍在。像素断言比较输入区与变更前画面，允许闪烁光标。

Linux 源码联编的当前操作见 [M35 单窗口脚本联调](m35-live.md)和 [M36–M38 项目模块与多窗口账本](m36-m38-live.md)。项目中心需要同时更新并重建支持 `--live-session` 的宿主。

以下为 M31 Windows 验收记录，使用配套的 libsimple `25bfeae3`。在 Ctrl+Shift+E 打开的项目与源码窗口中，点击“脚本联调”只运行可信项目。单窗口 Python、Lua 普通应用会在临时目录建立项目副本，工作台同步清单内 GUI 和入口脚本的保存。源目录不写入联调标记。脚本候选启动并通过页面检查后替换，迁移同名同种类的可读写标量。业务私有状态、集合、定时器和脚本更换时的控件输入不迁移。启动及 setter 可能产生业务副作用，使用测试数据。多窗口、原生服务、动态模块、桌面扩展继续显式重启。临时目录不提供执行隔离。

Windows 11、150% 复跑以下用例。实看 Lua 和 Python 计数器、联调状态与点击命中、同窗换页和新增字段。错误脚本保留旧动作，撤销授权后不再更新。重载后绑定新的页面监视器，否则后续保存不会刷新。

~~~powershell
python -B tests/live_win32.py build-m6/simple-studio.exe
python -B tests/hot_win32.py build-m6 $env:STUDIO_PYTHON_HOME/python.exe
~~~
