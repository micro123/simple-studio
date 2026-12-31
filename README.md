# Simple Studio

Simple Studio 是面向 libsimple NativeGui 的桌面开发工作台。可以编辑多文件 `.gui` 项目、检查属性和引用、预览未保存的修改，也可以从运行中的控件回到源码，构建指定目标并执行回归测试。

直接启动进入 Dock 工作台。默认尝试恢复上次正常关闭的工作区，首次启动或恢复文件不可用时显示项目中心。用 `--home` 跳过恢复，`--inspector` 单独打开检查器。**Ctrl+P** 快速打开，**Ctrl+Shift+P** 搜索命令，**Ctrl+Alt+P** 打开项目中心，**Ctrl+Shift+I** 打开停靠检查器。**Ctrl+Alt+G** 停靠或归还工具箱与控件树，配置候选后 **Ctrl+Alt+Y** 停靠或归还测试结果。F11 和 F2 在当前工作台检查候选，F4 定位源码。项目中心点 **浏览…** 可用系统目录选择器填入路径，也可直接输入尚未创建的目录。路径为空时点 **打开项目** 会选取并打开 Studio 项目目录。三文件脚本项目可直接打开，含 `assets.json` 的完整工程还需 `studio.json`。新建和打开项目会启动独立的项目工作台窗口。只有使用工作区文件的项目参与自动恢复。

| 想完成的工作 | 从这里开始 |
| --- | --- |
| 右键询问助手或按 Ctrl+Alt+H，查看当前选区和本地手册。项目修改审阅、跨页查询与运行诊断使用旧版构建 | [Studio 助手与 Responses 配置](docs/assistant.md)、[上游配置模板](examples/agent.example.json) |
| 在设计器生成绑定表单、列表与图表，编辑表达式和事件 | [M45 数据模型与复杂绑定](docs/m45-windows.md) |
| 使用语言服务、修复组件导入并预览跨页重命名 | [M46 多语言编辑与代码智能](docs/m46-windows.md) |
| 单步调试 Python 和 Lua 动作，查看运行控件和问题位置 | [M47 一体化调试](docs/m47-windows.md) |
| 实测多账户账本、隔离播放器、信号分析和 Studio 自编辑 | [M50 Windows 实际产品验收](docs/m50-windows.md) |
| 切换多项目、核对资源与构建依赖、使用安装版双轮发布 | [M49 工程与发布](docs/m49-windows.md) |
| 热更新账本规则、生成服务调用、将 C++ 批次交给原生图表 | [M48 实时联调与混合开发](docs/m48-windows.md) |
| 创建三文件脚本工程、复用模型编写无 GUI 程序 | [M15 Windows 验收与复跑](docs/m15-windows.md)、[普通宿主](examples/counter/host.cpp) |
| 在 Linux 新建账本、编辑页面、把 Python 计算接入 C++ 服务 | [M32 工作台回归与 M33 账本](docs/m32-m33-linux.md) |
| 在 Wayland 下验证中文输入、剪贴板、弹窗、拖放、文件选择与跨屏缩放 | [M34 原生 Wayland 验收](docs/m34-wayland.md) |
| 查看 Python、Lua 保存和生效版本，定位失败行并继续联调 | [M35 单窗口脚本联调](docs/m35-live.md) |
| 更新 Python、Lua 项目模块，同步账本窗口并保留编辑草稿 | [M36–M38 项目联调](docs/m36-m38-live.md) |
| 复跑当前 Linux 源码联编、脚本模型、设计器和诊断测试 | [Linux 源码联编验收](docs/linux-source-validation.md) |
| 在 Linux 上验证独立 SDK、安装目录、工作区恢复与中文输入 | [S13 Linux 验收](docs/s13-linux.md) |
| 从 Windows ZIP 启动、用安装 SDK 构建或检查 DLL | [安装与发布](docs/s12-install.md) |
| 调整停靠面板、查看快捷键、预览工作台自身 | [项目工作台界面](docs/workbench.md) |
| 第一次打开项目、预览、运行和定位 | [快速入门](docs/getting-started.md) |
| 补全属性、修改控件结构 | [编辑与诊断](docs/s7-editing.md)、[画布与组件设计](docs/m2-design.md) |
| 多选编辑公共属性、移除覆盖、定位共享样式 | [S16 选区属性与样式来源](docs/s16-properties.md) |
| 运行 Lua、Python 和 C++ 混合样例，配置绑定和共享主题 | [M3 绑定与脚本应用](docs/m3-validation.md) |
| 新建 Python、Lua、C++ 或混合项目，生成事件方法并实时预览 | [M4 项目与源码工具](docs/m4-validation.md) |
| 打包 Windows x64 应用、部署并验证重启 | [M6 发布与部署](docs/m6-windows.md) |
| 分析控件耗时、追踪脚本异常、审核 CI 截图与基线 | [M5 运行时诊断和回归测试](docs/m5-validation.md) |
| 定位资源、编译译文、切换语言 | [资源与译文](docs/s9-resources.md) |
| 复跑失败步骤、比较截图、分析慢帧 | [测试管理](docs/s10-results.md)、[运行时分析](docs/s11-frames.md) |
| 给已有应用配置预览、检查器和测试 | [项目接入](docs/project-integration.md) |
| 用播放器验证预览、滚轮、源码定位与持久化 | [S5 真实项目联调](docs/s5-integration.md) |
| 了解框架、Studio 和目标进程的职责 | [架构与数据流](docs/architecture.md) |
| 区分现有能力、验收范围和下一阶段计划 | [产品路线图](docs/simple-studio-roadmap.md) |

项目工作台以本地页面入口为起点。检查器、布局与输入追踪、帧分析、批量预览和语义录制也可以独立使用。按 **Shift+F9** 打开设计画布，可拖放静态控件、跨容器移动、调整尺寸、编辑组件输入或提取新文件。动态结构保持只读。可从 [双实例示例](examples/designer/Main.gui) 和 [M2 操作指南](docs/m2-design.md) 开始。

## 新建应用

按[脚本应用构建步骤](docs/m4-validation.md#构建和启动)开启两个语言后端。已打开项目时按 **Ctrl+Alt+P** 进入「项目与源码工具」，也可以直接从仓库根目录运行下列命令。选择空目录、语言和模板，核对差异后应用。点击「设计」打开工作台，点击「运行」启动业务进程。

```sh
python3 -B tools/studio_project.py center
```

## 从源码构建

源码联编方式使用本地 `libsimple` 源码。默认将两个仓库放在同一目录下，框架需包含 `libsimple/native_gui/inspection_client.hpp` 及 `InspectionClient` 的拾取、子树检查、布局追踪、输入追踪、帧采集和描边实现，以及共享预览头 `libsimple/native_gui/preview_settings.hpp`、源码保存头 `libsimple/native_gui/source_file.hpp` 和语义客户端 `libsimple/native_gui/semantic_client.hpp`。CMake 会在 Studio 的构建目录内编译框架，无需预先安装 SDK。

以下命令从本仓库根目录执行。准备 CMake 3.24 以上、Ninja、支持 C++23 的编译器、libclang、nlohmann_json 3.12 以上的 CMake 配置包和框架的 NativeGui 构建依赖。预览快照使用框架的 image 与 crypto 模块，需具备对应的 PNG 和 OpenSSL 构建依赖。Linux X11 联调测试还需 Python 3、Xvfb、xvfb-run、xauth、xdotool、xrdb、xrandr 和 xclip。

默认使用 C++ 原生助手。构建需安装 md4c 开发库和支持 SQLite FTS5 的 Python 3。Linux 仅在选用旧版助手时需要追加 `-DSTUDIO_NATIVE_ASSISTANT=OFF -DCEF_ROOT=/path/to/cef_binary`。详见[助手说明](docs/assistant.md)。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
```

若框架检出在其他位置，在配置命令中加上 `-DSTUDIO_LIBSIMPLE_SOURCE_DIR=/path/to/libsimple`。仅构建应用时可加 `-DBUILD_TESTING=OFF`，此时不会生成示例目标。

本机多个项目可复用 libsimple 的 Linux 共享 SDK。先在主库运行 `python3 -B tools/ci/build-linux-sdk.py --studio --jobs 4`，再在 Studio 指定安装包：

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSTUDIO_LIBSIMPLE_SOURCE_DIR= \
  -Dlibsimple_DIR="$LIBSIMPLE_SDK/lib/cmake/libsimple" \
  -DSTUDIO_NATIVE_ASSISTANT=ON
cmake --build build --parallel 4
./build/simple-studio --home
```

`LIBSIMPLE_SDK` 指向 `libsimple/build-shared-sdk/installed/linux-release`。这一方式不在 Studio 下重复编译主库；原生助手包含图片和UTF-8文件附件入口，详见[助手](docs/assistant.md#原生面板附件)。

在 Windows 上使用 MSVC 时，如果依赖的 DLL 分布在不同目录，可在配置时传入 `"-DSTUDIO_RUNTIME_DIRS=<目录一>;<目录二>"`。构建使用框架的运行时部署函数查找依赖。工作台需要框架的 `UiSourceSnapshot::imports`、`UiSourceNode::type_range`、`TextArea::set_retain_selection_on_blur` 和 `UiSourceBuffer::discard_changes`，请一起重建框架和 Studio。

## 使用 MarkdownView

启用原生助手的 Studio 已在工作台、页面分析、批量预览与内置预览宿主中注册 `MarkdownView`。例如在帮助页面中使用以下控件。

```text
component Main {
    MarkdownView Help {
        Padding: 16;
        Markdown: "# 采样设置\n\n按下 **Run** 开始采集。";
        WrapCode: true;
        SyntaxHighlight: true;
    }
}
```

独立应用和自定义预览宿主需链接 `libsimple::native_gui_markdown`，在创建页面前调用并检查 `Simple::NativeGui::register_markdown_view()`。仅在 Studio 预览成功不会改变目标应用的依赖。内置预览与助手不自动加载图片，不执行围栏内容。自有应用可通过 C++ 的 `MarkdownOptions` 显式提供已授权的静态图片及数据预览。

## 项目与多文档编辑

从相对于项目目录的一个页面开始，无需启动目标进程。

```sh
./build/simple-studio --project examples/project --entry Main.gui
```

选择第 8 行的第二个 Heading 引用，按 **F12** 或点击 **转到定义**。编辑区会打开 Parts.gui 并选中组件名。按 **Alt+B** 返回刚才的引用。也可在源码中点选类型名或导入路径后按 F12。**F6** 在文件、声明和源码间切换，**F8** 跨文件循环查看待核对项，**F5** 从磁盘重读入口并清空跳转历史。入口重读失败时保留上次快照。

需要跨进程恢复时，在初次打开命令末尾加上 `--workspace build/project.workspace`。下次只需运行 `./build/simple-studio --workspace build/project.workspace`。工作区旁的 `.recovery` 文件含未保存的源码，建议放在私有构建目录。详见[备份与冲突处理](docs/workbench.md#草稿恢复)。

每个文件只有一份草稿。单击页签或文件名切换，保留选区、阅读位置和撤销历史。页签上的圆点表示有未保存的修改。**Ctrl+Z** 和重做按钮操作当前文档，**Ctrl+S** 只保存当前文件。**Ctrl+W** 关闭页签，**Ctrl+Q** 退出。遇到关闭提示，先取消可以回到草稿继续编辑或保存。

工作台仅加载入口能到达的本地 `.gui` 文件。浏览、编辑本身不启动项目代码。未注册的自定义控件会提示核对。语法错误需修复后再保存。修改导入后，保存并按 **F5** 重建依赖。刷新会关闭现有页签并重开入口，有草稿时会停止。遇到外部修改时会保留本地草稿，请先复制需要留下的改动，再放弃冲突草稿并刷新。

要从运行中的目标查源码，在同一命令中指定应用 ID。目标需已启用调试端点并从同一入口加载页面。

```sh
./build/simple-studio --project "$PROJECT_DIR" --entry Main.gui --application "$APP_ID"
```

在检查器选择控件，按 **F4** 核对运行时实例、文件和依赖，在项目窗口选中声明。版本不一致时保留运行时记录和草稿。保存后按目标自己的方式重新加载，再在检查器按 **F5** 更新控件树。省略 `--entry` 时仍可按原有 D6 流程核对和修改单个 Width。详见 [S1 工作台验收与复跑](docs/s1-project.md)。

## 编辑与运行项目草稿

打开项目后用 **编辑 / Ctrl+F7** 打开中央编辑画布，**运行 / F7** 在同一区域执行真实交互。
控件树、属性、源码和保存沿用当前工作台。运行时启用“选择元素”可调整已有静态元素属性，
修改进入 Studio 草稿和撤销历史，**Ctrl+S** 保存；结构修改需 **停止 / Shift+F7** 返回编辑。
页面和脚本在独立宿主中执行，异常退出保留工作台草稿，可重新运行。
**F10** 和项目专属 `--preview-host` 继续使用独立预览。
支持范围和验证见[外部编辑与运行画布](docs/isolated-edit-run-design.md)。

普通页面使用随 Studio 构建的 `simple-studio-preview`。含自定义控件的项目可通过 `--preview-host` 指定自己编译的可信程序。以下示例需要 `BUILD_TESTING=ON`，使用 Windows PowerShell，从仓库根目录运行。

```powershell
cmake --build build --target simple-studio studio-level-preview
./build/simple-studio.exe --project examples/preview-project --entry Main.gui --preview-host ./build/studio-level-preview.exe
```

按 F7 后可以拖动示例的输入电平，或用方向键调节。打开 [示例配置](examples/preview-project/Main.preview.json) 修改 `sample.value`，保存配置并再次按 F7。自定义程序拥有当前用户的权限，只应运行可信程序。配置文件不能指定执行程序。详见 [S2 项目预览与验收](docs/s2-project-preview.md)。

## F9 属性、绑定与资源

在设计视图按 Ctrl+Alt+D 浏览模型和数据场景。可从工具箱拖入绑定表单、列表和图表，使用说明见 [M45 数据绑定](docs/m45-windows.md)。

```powershell
./build/simple-studio.exe --project examples/properties --entry Main.gui
```

把光标放到控件或属性上，按 **F9** 切换右侧「属性与绑定」。顶部选择控件或绑定。工具栏可按分类或名称排列当前声明、筛选或转到源码。**F6** 在选择器和源码间切换。展开下方的引用可跨文件跳转，用 **Alt+B** 返回。

- 点击色块打开颜色编辑器，直接按 **Ctrl+V** 替换 HEX 色值。可省略 `#`，支持 RGB、RGBA、RRGGBB 和 RRGGBBAA，透明度在末尾。红框表示格式无效，修正后才能应用。点开 Margin 或 Padding 左侧的展开按钮，按左、上、右、下编辑。行内「应用」写入文档草稿，支持撤销，**Ctrl+S** 保存。表达式仍受来源权限约束。
- **保存配置** 直接写入入口旁的 `Main.preview.json`。例如选择资源 `paper`，输入带引号的 `"#e4efff"`。若要保留仓库样例，请在副本练习。
- **F7** 运行 A 组，**F10** 运行 B 组。两个窗口依次启动，共用资源和样例。示例首次打开时可按 **Ctrl+F10** 严格编译译文，完成后按 **F7** 查看中文，按 **F10** 查看英文。使用 **Ctrl+R** 反查资源与译文。详见 [资源与译文](docs/s9-resources.md)。

## 从工作台构建、调试和回归

在有编译环境的 PowerShell 中启动工作台。以下示例使用上文的 Release 构建和 `BUILD_TESTING=ON`。只加载自己信任的候选配置，它指定了本机要运行的 CMake 和应用程序。

```powershell
./build/simple-studio.exe --project examples/run-project --entry Main.gui --candidate ./build/studio-source-target-Release.studio.json
```

按 **F11** 构建并连接控件检查器，按 **F2** 构建并执行一条 D7 测试。两种操作都使用磁盘文件，未保存的草稿继续保留。按 **Shift+F11** 或点“结束”停止当前候选，再切换任务。示例通过时显示“回归通过 5 步”。接入自己的应用、复现失败和核对版本见 [S4 使用与验收](docs/s4-run.md)。

## 连接第一个应用

在同一用户的桌面会话中打开两个终端，分别执行以下两条命令。等目标输出 `ready` 后启动 Studio。

```sh
./build/studio-target
./build/simple-studio --application studio.fixture
```

第一扇窗口包含四个节点。展开 Settings，选择 Reset，右侧显示它的类型、编号和父节点。切到第二扇窗口后应只显示 About。按 **F5** 刷新，按 **Ctrl+Q** 退出 Studio，目标进程可以继续运行。

直接运行 `./build/simple-studio` 可从界面填写应用 ID 和端点名。默认端点名为 `native-gui`，也可用 `--endpoint` 指定。应用必须主动开启自动化端点。连接失败时先核对目标进程、应用 ID、端点名及运行时目录。使用 `--light` 启用浅色主题，默认深色。`--verbose` 可记录连接状态、节点编号、快照序号和提交帧号。

Studio 按需采样。目标退出后，下次读取时会清空旧树并报告断开。目标重启后可重新连接。若采样达到端点预算，节点数只代表收到的部分，不能据此判断目标缺少某个控件。

### 查看整窗样本以外的子树

如果目标开发者能提供本次运行的窗口、场景和节点编号，可用 `--subtree 窗口:场景:节点` 从指定位置读取。下面的编号仅为示例，需与正在运行的目标核对。不要复用上次启动的编号。

```sh
./build/simple-studio -a studio.layout --subtree 1:1:4 --light
```

从显示的根展开并选择控件。父节点在样本外时仍显示编号，父级按钮不可用。F5 刷新同一子树。切换到其他窗口或断开后清除子树范围，重新连接默认读取整窗。子树也有预算限制，Studio 不会自动拼接不同快照。

## 复现布局样例

Windows 和 Linux X11 源码联编测试构建还会生成 `studio-layout-target`。在两个终端分别运行以下命令，目标进程会把诊断样本写到标准输出。

```sh
./build/studio-layout-target --pick > build/layout.jsonl
./build/simple-studio -a studio.layout
```

1. 把目标窗口缩到 480 dp 宽。在 Studio 点击 **拾取**，再点击目标中的 A3。也可以在左侧展开 A3View，选择 A3。右侧可见按钮宽 144 dp，交集宽 112 dp，右侧超出 32 dp。
2. 点击 **父级**（Alt+P）查看 A3View 的裁剪范围，点击 **返回**（Alt+B）回到 A3。两次操作使用同一快照。Studio 中用 **F6** 在树与详情之间切换焦点，详情可用方向键、Page Up／Down、Home 和 End 滚动。
3. 在目标窗口按 **F6** 滚动 A3，再回 Studio 按 **F5**。仍选中原按钮，交集宽变为 144 dp。当前声明和最近接纳的几何可能来自不同时刻，请分开看快照序号与提交帧号。
4. 选择 A4。边界完整时仍可能显示不下长文字。几何交集不能证明文字完整、无遮挡或可以点击。

`--pick` 仅为样例显式开启 `allow_inspection_control`。在目标按 Esc 或在 Studio 点击取消，可退出拾取并保留原快照。未授权时可以从树选择。每次刷新会清空父级返回路径，换窗、断连或节点失效后清空原选择。在目标窗口按 **F7** 可重建同名 A3 以复查失效提示。

## 追踪下一次布局

[M7 检查器面板](docs/m7-windows.md)支持直接点击记录。焦点在详情中时用 **← / →** 逐项浏览，也可以用 **Alt+← / Alt+→** 或上一项、下一项按钮。每页五项，跨页时自动更新。**Page Up / Page Down** 滚动详情。这里的 F8、F9 只作用于检查器窗口。

在样例中选中 A4，点击 **追踪布局** 或按 **F8**。在 10 秒内稍微调整目标窗口高度。右侧的追踪结果显示新提交帧、文字可用宽度、实际排版宽度、字形裁剪，以及选中路径上每次测量和排列。选中测量行对照约束和返回值，选中排列行对照槽位、边界和两层裁剪的叠加图与 dp 数值。下面的快照仍来自追踪前，按 **F5** 重新读取。

- 选中样例的自绘标题，按 **F8** 后调整目标窗口高度。两段文字按绘制顺序列出，第二段超宽。追踪只提供排版数据，不传输正文。
- 对 A2 做同样操作。两个按钮的边界都完整，只有 A4 的文字宽度超出可用空间。
- 在 480 dp 宽、A3 尚未滚动时追踪一次。再按 **F8**，到目标按 **F6** 滚动。两次文字宽度相同，第二次的裁剪范围恢复完整。
- 再按 **F8** 或点击 **取消** 结束等待。不改变目标布局时等待自然结束。普通浏览无需打开追踪。跨进程布局追踪和拾取共用目标的 `allow_inspection_control` 权限。

详见 [D2 操作、证据与限制](docs/d2-layout-tracing.md)。

## 检查点击和滚轮

以下 `studio-input-target` 样例由 Windows 和 Linux X11 源码联编测试构建生成。在两个终端分别启动目标与 Studio，样例与工具须使用同一版框架重建。

```sh
./build/studio-input-target
./build/simple-studio -a studio.input
```

1. 在树中选中 **Save**，按 **F9** 开始采集。在目标窗口按 **F6** 打开浮层，点击盖住 Save 的按钮。回到 Studio 按 **F9**，查看实际收到点击的浮层、焦点与指针捕获。
2. 在目标按 **Esc** 关闭浮层。展开 **Levels**，在 Studio 中选中 **Gain**，再次开始采集。在滑块上向上滚两格，停止后比较两条滚轮路由。第一格使值到达 100，第二格由外层滚动容器接手。
3. 按 **F5** 刷新控件树。采集覆盖目标窗口，已有选择用于对照。描边需要目标授予 `allow_inspection_control`，未授权时仍可从树选择并追踪输入。

同一次路由按接收顺序分行显示。选行后查看原始目标、接收者、焦点、捕获、窗口与局部坐标。未采到的绘制裁剪标为未知。详见 [D3 输入路由、裁剪与记录缺口](docs/d3-input-tracing.md)。

## 分析帧耗时与重绘来源

分别启动软件绘制样例和 Studio。

```sh
./build/studio-frame-target
./build/simple-studio -a studio.frame
```

1. 保持目标不动，在 Studio 按 **F10** 开始，再按 **F10** 停止。没有成功帧时会显示空结果。采集不会主动要求目标重绘。
2. 再开始采集，切到目标按 **F6**，等约一秒后按 **F7**。F6 让 Pulse 周期性请求重绘，显示内容保持不变。F7 让它请求布局，并在录制时模拟一次耗时操作。
3. 回到 Studio 按 **F10**。默认选中最慢帧。点击时间轴上的柱子定位任意一帧，或用 **Alt+左 / 右** 比较相邻帧。先看窗口线程的阶段耗时条，再下滚查看热点、请求来源和区域表。点击 **最慢帧** 返回峰值。按 **F5** 退出结果并刷新控件树。

F10 采集整个目标窗口，并按相邻成功提交关联输入交付。点击目标的 Pulse 可复现[输入与慢帧关联](docs/s11-frames.md)。选中 F7 触发的慢帧，可看到说明控件的两次重绘请求和 Pulse 的一次布局请求合并到同一帧。详见 [D4 复现与成本对照](docs/d4-frame-tracing.md)。

## 批量预览本地页面

```sh
./build/simple-studio --preview examples/quality.json
```

无需连接目标进程。左侧按窄屏和宽屏分组，选择一行查看对应的截图与声明位置。用 **Alt+上下** 切换配置，用 **Alt+左右** 切换检查点。示例故意让窄屏英文标题超宽，另有预期省略与单行滚动作为对照。加 `--light` 只改变工作台配色，加 `--verbose` 可读取每组 JSON 结果。详见 [D5 预览计划和判断依据](docs/d5-preview.md)。

使用两个新目录保存基线并跨进程比较。打开工作台后等八组完成再退出。

```sh
./build/simple-studio --preview examples/quality.json --snapshot build/before
./build/simple-studio --preview examples/quality.json --baseline build/before --snapshot build/after
```

`report.json` 保留每组配置、声明、结果和差异像素数。发生变化时另有 `diff-编号.png`。预览计划可选 `ready_node` 和 `ready_ms` 指定就绪条件。

## 从运行时定位源码

```sh
./build/simple-studio --project /path/to/project --application your.app.id
```

选中控件后按 **F4** 核对本地页面与运行时实例。导入页面显示实例和组件定义，任一依赖过期时停止定位。写入只支持单文件页面中的唯一静态 `Width`。输入新值后按 **Ctrl+Enter** 预览差异，按 **Ctrl+S** 确认保存。**Alt+Z** 可撤销草稿，保存后的反向修改仍需确认。写入不会热更新目标。详见 [D6 独立样例与写入条件](docs/d6-source.md)。

## 录制语义回归测试

以下 `studio-record-target` 样例由 Windows 和 Linux X11 源码联编测试构建生成。

```sh
./build/studio-record-target &
./build/simple-studio -a studio.record.fixture --record build/settings.py
```

在 Studio 选中控件，按 **F6** 在目标中激活或切换。用 **F7** 添加可见性等待，**F8** 记录开关或数值预期。对单值范围控件可用 **Alt+V** 编辑，**F6** 提交，读回实际值后再按 **F8**。**Ctrl+S** 导出 Python 脚本。首版针对单窗口和唯一标识，目标必须主动授权动作。脚本可在新目标进程独立复跑。见 [D7 八步录制与失败对照](docs/d7-recording.md)。

## 验证产物

验收文档记录当时的版本、操作、结果和限制。文中的截图、日志和采样路径是复跑时的输出位置。按 [D 系列复跑说明](docs/d-series-validation.md#复跑)可在独立临时目录中重新生成并检查六组界面截图。

每轮核对结束后及时清理本轮生成的截图、日志、采样数据和临时脚本。常规 CTest 的布局采样和项目副本放在临时目录，结束时自动清理。需要保留布局采样时，给 `tests/layout_baseline.py` 显式传入输出目录。保留构建缓存、正式测试程序、仍用于比较的预览基线和需要复用的录制脚本。清理时只删除本轮创建的文件，避免整目录清空 `build/`。

## 开发记录

- [R0 联调记录与复现步骤](docs/r0-validation.md)
- [L0 布局样例与载荷基线](docs/l0-baseline.md)
- [L1 只读布局数据联调](docs/l1-validation.md)
- [L2 布局视图与交互联调](docs/l2-validation.md)
- [L3 源码联编验收、播放器联调与成本](docs/l3-validation.md)
- [D 系列深化与验收边界](docs/d-series-validation.md)
- [D2 单次布局追踪联调](docs/d2-layout-tracing.md)
- [D3 输入与绘制联调](docs/d3-input-tracing.md)
- [D4 帧分析联调](docs/d4-frame-tracing.md)
- [D5 批量预览联调](docs/d5-preview.md)
- [D6 运行时与源码联动](docs/d6-source.md)
- [D7 录制与脚本复跑](docs/d7-recording.md)
- [S1 多文档项目与运行时定位](docs/s1-project.md)
- [S2 独立预览宿主](docs/s2-project-preview.md)
- [S3 属性、模型与资源](docs/s3-properties.md)
- [S4 构建、运行和回归](docs/s4-run.md)
- [S5 真实应用集成](docs/s5-integration.md)
- [S6 统一工作台](docs/workbench.md)
- [S7 编辑与属性](docs/s7-editing.md)
- [S8 静态设计画布](docs/s8-design.md)
- [S9 资源与译文](docs/s9-resources.md)
- [S10 测试管理](docs/s10-results.md)
- [S11 运行时分析](docs/s11-frames.md)
- [S12 安装与发布](docs/s12-install.md)
- [S13 Linux 工作台与工程稳定性](docs/s13-linux.md)
- [M2 画布操作、多文件组件和播放器复跑](docs/m2-design.md)
- [产品路线图](docs/simple-studio-roadmap.md)
- [组件库、设计数据与原生预览](docs/design-library-and-native-preview.md)
- [布局检查器分阶段计划](docs/native-gui-layout-inspector-plan.md)
