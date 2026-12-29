# 项目工作台界面

[设计控件树](m43-windows.md)支持 Shift 连选、Ctrl 增减选区、拖动排序和换父。右键打开结构菜单，F2 可改名。

在仓库根目录运行以下命令可以用 Studio 打开自己的界面源码。将 `build` 换成当前的构建目录。

```powershell
cmake --build build --target simple-studio
./build/simple-studio.exe --project ui --entry Workbench.gui
```

[Workbench.gui](../ui/Workbench.gui) 声明标题栏、命令区、活动栏、停靠区、工具面板和状态栏。F7 在中央运行 1080 × 740 dp 的外壳，F10 独立预览 920 × 560 dp 的第二组配置。预览没有项目控制器，中央停靠区为空。修改界面文件后重新构建并重启工作台，可检查带文档和面板的实际交互。构建与安装都会在可执行文件旁部署 `ui/Workbench.gui`、`ui/Studio.png` 和 `ui/StudioIcons.ttf`。

用 Ctrl+P 打开脚本、原生代码、配置和图片标签，Ctrl+Alt+O 打开构建与动作调试面板。文档操作、冲突处理和调试输入见 [混合文档与调试](m42-windows.md)。

文件菜单的“关闭项目”会结束当前项目会话并返回起始页；有未保存文档时可取消关闭或放弃修改。
取消后保留所有草稿，确认关闭后释放项目、预览与助手。起始页没有项目时，该菜单项不可用。
从起始页打开或新建项目后，原起始窗口会关闭；从项目中的“项目中心”打开其他项目后，只移除该起始页签。

## 编辑与运行

编辑和运行共用中央画布及当前控件树、属性、源码与保存入口。页面实例、脚本、布局和绘制
由外部宿主拥有；异常退出时工作台保留草稿和撤销历史，中央提示重启。
编辑时切到画布左上角的箭头，单击画布控件或左侧控件树中的行，蓝色选框、属性面板和源码选区会一起更新。
此时标题栏的“选择元素”保持灰色。移动缩放模式下左键用于平移，点箭头即可恢复选取。
运行时点击页面执行真实交互；点击“选择元素”后拾取控件，通过右侧属性面板调整并保存。
运行中只能修改已有静态元素属性，结构操作需停止后执行；绑定和动态重复元素保持只读。
具体接纳与支持范围见[外部画布设计](isolated-edit-run-design.md)。

## 图标

- 标题栏的应用标志用 `ImageView` 加载 `@bin:/ui/Studio.png`，保留原图颜色和透明度。需要给 `Icon` 提供位图时，可以用 `Bitmap: model.icon_frame` 绑定已经解码的 RGBA8 帧。
- 调试、回归、预览、编辑、属性和状态栏等单色图标使用 `Studio Icons` 字体。按钮通过 `ActionCaption` 将图标与可读文字组合，图标随前景色变化。内置预览宿主按族名注册字体，项目窗口还将其用于页签和列表文字的缺字回退。标题栏空间足够时显示当前文档和未保存标记，窄窗口保留页签上的文件名。
- [矢量图形和码位表](../tools/studio_icons.py) 定义 23 个字形。调整后运行 `uv run tools/studio_icons.py` 重新生成固定字体资源，再构建 Studio。日常构建直接使用字体文件，无需安装字体、Python 或字体生成依赖。

## 操作

| 区域 | 用法 |
| --- | --- |
| 标题栏 | 拖动左侧标题或空白处移动窗口，双击最大化或还原。圆点标记当前文档有未保存的修改。右侧编辑 / Ctrl+F7、运行 / F7 在中央切换模式；运行时“选择元素”启用拾取，Shift+F7 返回编辑。F10 独立预览第二组配置。传入候选文件后出现调试 F11、回归 F2 和结束 Shift+F11。 |
| 菜单和工具栏 | F5 重新读取项目，F12 转到定义，Alt+B 返回。Ctrl+S 保存当前文档，Ctrl+W 关闭当前页签。关闭有修改的文档或退出时可取消或放弃修改。 |
| 活动栏 | Ctrl+B 切换项目文件，点击「大纲」切换当前文档的结构，F9 切换属性与绑定。点击「问题」或按 F8 跳到下一处问题，包括属性类型错误和待核对引用。F6 在当前可用的列表、输入框和编辑器之间切换焦点。 |
| 属性与绑定 | 顶部选择对象或绑定，工具栏可切换分类、按名称排序、筛选和源码定位。点击分类标题折叠或展开。左列选中属性名，右列原位编辑。四边距可展开，色块可打开 RGBA 色板。底部显示属性说明，展开引用可跨文件跳转。 |
| 停靠区 | 拖动页签到引导标记，中央合并为一组，边缘分割。拖动分隔线调节尺寸。点工具页签的 × 收起，点左侧对应入口重新打开。关闭文档仍经过草稿检查。 |
| 编辑与设计 | Ctrl+J 打开[源码补全](s7-editing.md)。Shift+F9 切换[画布与组件设计](m2-design.md)。Ctrl+单击多选，Alt+拖动框选，中键平移，点击百分比恢复原始尺寸。结构编辑和源码共用撤销历史。 |
| 资源与译文 | Ctrl+R 搜索引用，Ctrl+F10 严格编译。完成后重新预览才能看到变化。见[翻译配置](s9-resources.md)。 |
| 测试结果 | 指定候选后，Ctrl+F2 展开或收起[测试结果](s10-results.md)。F2 运行语义用例。配置视觉计划并创建基线后，Shift+F2 比较截图。 |
| 编辑器和状态栏 | 编辑器按源码词法标记着色。底部显示活动文件的扩展名、项目统计和当前提示。文本显示行列与编码，图片和 ICO 图标显示只读，SVG 按源码编辑。预览、运行及定位消息按需显示。 |

快捷键随当前窗口变化。独立控件检查器中，F8 追踪布局，F9 追踪输入，F10 开始或停止[帧分析](s11-frames.md)。要操作项目预览或属性面板，先切回工作台。

选中组件实例时，画布上方显示参数、修改范围和表达式。修改前核对「当前实例」或「共享默认」。提取新文件前会显示两份文档的差异，确认后先生成草稿。详见[保存与冲突处理](m2-design.md#s15-实例定义和新文件)。

## 实现边界

[项目控制器](../src/project.cpp) 通过 `UiDocument` 实例化页面并绑定控件。文件、文档大纲、属性与绑定是三个独立的 `DockItem` 组件。它们和动态创建的文档共用 NativeGui 的 `DockLayout` 和 `DockWorkspace`。初始分组、分割比例、命令回调和文档会话由 C++ 管理。编辑器复用 `UiSourceBuffer::tokens()` 和 `TextArea` 的文字着色接口，编辑、撤销和保存仍操作同一文档。

打开项目中的 `.gui` 文件或恢复工作区里的活动设计文档时，默认在中央编辑区显示完整设计画布。同一次会话中，每个已打开的页签记住手动选择的设计、拆分或源码视图。从运行时检查器定位源码时，完整画布会切到拆分视图并选中对应代码。其他文本文件仍直接进入源码编辑器。

设计模式仅在中央隐藏源码，拆分模式在中央上下显示画布和源码，左右工具面板保留完整高度。控件树与工具箱停靠在左侧；进入设计时暂时收起重复的文档大纲，退出后恢复。画布工具栏复用 `CommandBar` 的溢出菜单。外部画布的区域通过 `Container::move_child` 在文档槽位间保活移交，源码编辑器、撤销历史、画布缩放和滚动仍属于原文档。

### Windows 设计器回归

在 Windows x64、150% 缩放下检查了深浅主题。新建会话及恢复工作区时，设计页直接显示控件树、完整画布和属性面板。切换 Lua 文件后返回设计页、切换拆分与源码、从运行时定位到跨文件定义、键盘与鼠标选取、最大化及还原均通过。实窗拖动右边、下边和两个下角时，悬停、按住、拖动和释放阶段均保持对应方向的缩放光标。

以下脚本使用独立桌面检查工作区、画布联动和窗口范围，并在消息文件仍有重命名句柄时验证预览进程能处理首条命令、报告下一条无效命令。系统光标需在交互桌面另行检查。

```powershell
python -B tests/isolated_win32.py tests/canvas_selection_win32.py build/simple-studio.exe
```

## 使用本机 Automation 验收

以 `--automation ID` 显式发布工作台自身的本机端点，例如：

```powershell
./build/simple-studio.exe --project examples/counter --entry Main.gui --automation studio-workbench-check
```

端点复用 NativeGui `AutomationEndpoint`，开放同用户的结构、内容、语义动作、编辑、输入、窗口管理、截图及检查控制；普通启动不发布该端点。窗口关闭时撤回。`--application` 用于连接被检查的应用，与发布自身的 `--automation` 含义不同。只有在受信任的本机验收会话中使用。

将 SDK 的 `share/libsimple/automation` 和 Pillow 模块目录加入 `PYTHONPATH` 后运行：

```powershell
python -X utf8 -B tests/workbench_automation.py build/simple-studio.exe "$env:DEVTOOLS" build-workbench-check/run
```

`DEVTOOLS` 指向同批 SDK 的 `simple-native-devtools`，其依赖目录须在 `PATH` 中。脚本使用原生控件身份、真实输入路径和成功帧，检查深浅主题、设计／拆分／源码、跨文档草稿与缩放、按钮裁切、右键命令、最大化还原和正常关闭。输出到指定的新构建目录，需复跑生成。截图不包含 WebView2 浏览器像素，助手网页须另做 Web 回归并查看实际嵌入画面；几何断言不能代替 UI/UX 查看。

## S6 工作区和菜单

文件、视图和运行菜单与工具栏共用操作。菜单快捷键由 NativeGui 处理。视图菜单可还原默认布局，运行菜单在配置候选后显示调试与回归。检查器保持独立窗口。

视图菜单提供“助手供应商设置…”与“重启助手”，命令面板也能查找；助手面板顶部有对应按钮。
供应商地址、模型和认证保存到用户配置，保存后重启助手加载；具体规则见[助手配置](assistant.md#在-studio-中设置)。

```powershell
./build/simple-studio.exe --project examples/properties --entry Main.gui --workspace build/example.workspace
./build/simple-studio.exe --workspace build/example.workspace
```

首次指定不存在的工作区文件，可以同时传入 `--preview-host` 和 `--candidate`。退出时用 Core 原子写入器保存项目路径、入口、主题、工具路径、已打开文档、活动页签和 DockWorkspace 快照。文件包含本机路径，放在本地构建目录，不随项目提交。重开只指定可信工作区，启动工具仍需显式操作。未指定工作区时会话只在进程内保留。页签用项目相对文件名的摘要标识，重新解析后缺失的依赖由布局恢复接口剔除。草稿按关闭确认处理，不把未保存的正文写入工作区。

S6 的基线是 Studio `4038e1f` 和 libsimple `3b423e42`。深浅主题分别重开两个文档，核对活动文档、隐藏大纲、属性页、宿主与候选路径和完整布局，确认没有启动进程。检查了窄窗菜单、方向键、Escape、快捷键及工具栏。运行回归需要从 MSVC 开发终端启动，缺少 Windows SDK 库路径时重新链接候选失败，修正终端环境后两个主题均通过。

## 草稿恢复

从 [S13](s13-linux.md) 起，带 `--workspace` 的会话会保存各文档选区和滚动位置。内容与记录匹配时才恢复该视图。旧版工作区没有视图记录，仍可重开。请为每个运行中的会话使用独立的可信工作区。

- **编辑中**　首次修改后约 400 毫秒，工作台在主线程备份当前所有未保存的文档。连续输入不会推迟已安排的备份。备份文件为工作区文件名加 `.recovery`，含明文源码。请与工作区一起放在本地私有目录，避免提交。未传 `--workspace` 时不落盘备份。
- **异常退出**　用同一条 `--workspace` 命令重开。上次成功备份之后的输入可能丢失。恢复的文档仍显示为已修改，检查内容后按 **Ctrl+S** 才会写回源文件。原进程的撤销历史不会恢复。
- **外部修改**　如果磁盘内容与备份基线不符，工作台保留磁盘文件和整批备份，暂停自动备份。先另存当前需要保留的内容，关闭工作台，把 `.recovery` 移到安全位置。按 `drafts` 下的相对文件名取出 `text`，与磁盘版逐份比较、合并。再次打开时恢复自动备份。
- **保存或放弃**　保存或确认放弃单份草稿时立即刷新备份。所有草稿都已处理或确认放弃全部并退出时清理当前会话的备份。冲突备份保留。

## Windows UI 与交互验收

以 Studio `4038e1f` 之后的工作区为基线，Windows x64、MSVC Release、软件绘制、150% 缩放。使用 `examples/project`、`examples/properties` 和设置页核对深浅主题、单文档与多文档、带和不带构建候选的布局。

- 未保存退出时，曾因禁用态文字变灰导致深色活动页签变白。libsimple 改用停靠区的前景色选择活动底色。在深浅主题下，分别对项目、源码和属性页签采样，弹出确认前、确认中和取消后三次底色一致。库内复跑 `native_gui_control_tests "[dock-layout]"`。
- 属性列表用 `ItemsView` 承担整行选择，`PropertyRow` 只绘制内容。复核两种窗口尺寸下的图标、缩进、选中色、短值与滚动条间距。属性脚本用 Pillow 检查控件名、选中属性、右侧数值及资源标签相对行中心的偏差，容差为 2 dp。原先偏上的标题未通过，调整后两个主题均通过。
- 实际查看 1080 × 740 和 920 × 560 dp 窗口。小尺寸下预览 B 和停止曾被系统按钮盖住，改用标题栏右侧命令区后复验通过。关闭确认期间隐藏标题栏重复文件名，保留问题、放弃和取消按钮。验证了窗口拖动、双击最大化与还原、边缘命中和未保存退出取消。
- 用鼠标拖动分隔线，检查停靠引导，将大纲合并到项目组并用活动栏切回项目。复核页签关闭与重新打开、Tab 焦点、F6 切换、大纲和编辑器滚动、属性编辑与撤销、禁用、悬停和按下状态、标题栏图标和系统窗口图标。
- 属性脚本在首帧立即点击时偶发未移动光标。保留原字段断言，检查系统大小图标并在点击前等待 200 ms。调整后重复启动并定位模型绑定 36 次，完整深浅主题属性脚本连续通过 3 次。该等待只用于桌面测试。
- 图标更新后复查深浅主题的标题栏、命令、停靠页签、文件和大纲列表、属性、关闭确认及状态栏。收窄到 920 dp 时，标题栏隐藏重复的文件名，预览 B、停止和窗口按钮仍可见。
- 项目窗口、F7 和 F10 预览均通过自定义标题栏检查。验证安装目录内的页面和图标能加载，在依赖 DLL 目录已加入 `PATH` 的环境下启动并预览。当时的 S6 安装目录未包含全部外部 DLL。当前 Windows ZIP 的依赖检查与干净目录复跑见 [S12 安装验收](s12-install.md)。

从已配置依赖的开发终端复跑，按[快速入门](getting-started.md)准备目标和测试输入。两项 CTest 及下列桌面脚本覆盖索引、布局、导航、预览、属性、调试和回归。两组播放器桌面脚本见 [S5 联调](s5-integration.md)。仅在 Windows 验证。

```powershell
cmake --build build --target studio-project-tests studio-layout-tests
ctest --test-dir build --output-on-failure
python -B tests/project_navigation_win32.py build/simple-studio.exe
python -B tests/project_preview_win32.py build/simple-studio.exe $env:STUDIO_TEST_FONT
python -B tests/project_properties_win32.py build/simple-studio.exe $env:STUDIO_I18N
python -B tests/project_workspace_win32.py build/simple-studio.exe build/studio-source-target-Release.studio.json
python -B tests/project_run_win32.py build/simple-studio.exe build/studio-source-target-Release.studio.json
```

`STUDIO_TEST_FONT` 指向本地测试字体文件，`STUDIO_I18N` 指向 `simple-i18n` 可执行文件。

## M17 工作台布局和拖动测量

在 `48ff041` 上加入 M17 的面板偏好和帧测量。工作区保存 Dock 布局、属性分类或名称排序以及筛选栏的开关，筛选字符串不写入工作区。还原默认布局会恢复分类并隐藏筛选栏。

```powershell
python -B tests/project_workspace_win32.py build-m6/simple-studio.exe build-m6/studio-source-target-Release.studio.json
python -B tests/resize_win32.py build-m6/simple-studio.exe
```

Windows x64、150% DPI、Release、空闲交互桌面。工作区脚本隔离状态目录，实际打开第二个文档、隐藏大纲、切换排序与筛选，重开后核对两套主题、当前标签、Dock 布局、属性偏好及工具未自动启动。实看筛选栏与名称排序高亮、缩窄后的属性面板，名称列、编辑器、色块与工具栏可辨认。F9 切换和鼠标分隔条命中通过。

| 操作 | 成功帧 | 帧耗时 P95（ms） | 布局 P95（ms） | 消息往返 P95（ms） |
| --- | ---: | ---: | ---: | ---: |
| 属性关闭时缩放 | 68 | 3.990 | 0.607 | 1.78 |
| 属性打开时缩放 | 68 | 4.878 | 0.931 | 3.10 |
| 拖动属性分隔条 | 65 | 4.363 | 0.732 | 0.90 |

脚本在子进程启用 `STUDIO_FRAME_TIMINGS` 和 `--verbose`。输出目录中的 `resize.log` 由复跑生成。每条 timing 依次记录提交序号、逻辑宽高、绘制命令数、总耗时及准备、布局、记录、渲染、交换、接纳微秒数。独立计算各列分位数。帧耗时覆盖窗口交换返回，不衡量显示器实际刷新或合成器延迟。未复现持续卡顿，不能据此认定后台编译时的卡顿原因。

## M25 快速命令与布局

活动栏下方三个图标依次是快速打开（Ctrl+P）、命令面板（Ctrl+Shift+P）和工作台布局。项目中心改用 Ctrl+Alt+P。文件列表来自当前 GUI 文档索引，命令按名称和快捷键筛选，灰色项不可执行。选择设计布局显示拆分画布、大纲与属性，代码布局保留工程树，调试布局打开控件检查器。Ctrl+Alt+T 切换当前文档的会话固定状态。Ctrl+Alt+W 关闭其他未修改文档，保留固定项和草稿。

工具栏设计、拆分和源码按钮使用矢量字形，鼠标悬停显示名称。新增图形的轮廓保存在 tools/workbench_icons.json，随原有字形一起重建字体。

Windows x64、150% 实跑 `python -B tests/commands_win32.py build-m6/simple-studio.exe`，两种主题下查找并打开第二个文档、固定、关闭其他和切换三种布局。实看命令列表、禁用项、过滤输入和选中视图高亮。布局预设调整现有工作区的可见面板，尚不单独持久化三份自定义布局。

## M30 项目查找

Ctrl+Shift+F 或命令面板选择“项目查找”，按区分大小写的原文搜索项目索引中的 GUI 文档，包含未保存内容。每行显示首处，最多 128 行。Enter 选中原文，返回恢复上次选区和滚动位置。正则操作在项目工具执行，读取磁盘上的 GUI 文件。查找逐行匹配，替换按整份文档启用多行锚点，支持捕获组。先核对差异，再决定是否加 --apply。写入后可用 undo。

~~~powershell
python -B tools/studio_project.py search-regex examples/project 'FontSize:\s+\d+'
python -B tools/studio_project.py replace-regex examples/project '(FontSize:\s+)18' '\g<1>20'
python -B tests/search_win32.py build-m6/simple-studio.exe
~~~

Windows 11、150% 实窗核对了候选文字、文件行号、输入焦点、回车跳转、目标高亮与返回。Parts.gui 第 4 行的 FontSize 选区为 76 到 84 字节。项目工具测试覆盖分组替换及撤销。此用例使用内置查找。

### 自定义布局与文档组

布局面板提供三份独立的自定义布局，可保存、应用和删除。使用 --workspace 时随工作区文件保存分组、停靠比例、设计视图模式与固定标签。固定状态属于文档，在不同布局间共用。未指定工作区时自定义布局只保留在当前会话。Ctrl+Alt+R 向右拆分，Ctrl+Alt+B 向下拆分，Ctrl+Alt+J 移回主文档组。拖动标签到目标区域中心标记合并，边缘标记拆分，标签间的标记调整顺序。

Windows 11、150% 实跑 `python -B tests/layouts_win32.py build-m6/simple-studio.exe`。实看双栏源码、分隔条、固定标签关闭按钮隐藏及合并后的活动页。重开工作区后应用保存的布局，真实鼠标拖动右侧标签到左组中心，核对持久化结果中同组两份文档。

### 项目正则替换与跨语言定位

Ctrl+Shift+H 打开项目与源码窗口的查找模式。上方两栏填写模式及替换文字。可在 GUI、Python、Lua 和 C++ 源文件中搜索磁盘原文，输出文件和行号，并报告 Python 语法错误。定位按钮打开首个匹配的非 GUI 源文件，编辑器提供词法高亮、Ctrl+J 成员候选和 F12 文件内定义跳转。没有配置外部服务时，C++ 使用词法索引，不解析编译器重载和宏。GUI 原文或正则替换会重新解析并预览差异，通过应用按钮提交，整体撤销可还原。工作台按 F5 重读。

Windows 11、150% 运行 `python -B tests/replace_win32.py build-m6 $env:STUDIO_PYTHON_HOME/python.exe`。实看捕获组模式、替换文本、差异和应用按钮，核对账本字号更换与整体撤销。项目工具测试验证跨语言检索没有运行项目入口。

## M25–M31 增强回归记录

Windows 11 x64、150% 桌面，MSVC Release，Studio e6cb5a8 加本轮联调改动，libsimple 25bfeae3。Studio CTest 11 项通过，框架源码测试 33 例、18739 项断言通过。实窗用例分组串行执行，18 组通过。命令面板两种主题、布局拆分与合并、拖放参考线、模板与插槽、属性选区、字体和最近值、模型描述、捕获组替换、脚本调试与联调均在范围内。截图和日志留在本地构建目录。完整发布、远端 CI、其他缩放与平台不在本次复测范围。随后又补测了[字体族、图标和主题图片](s16-properties.md)以及下文的三种语言服务。

~~~powershell
ctest --test-dir build-m6 --output-on-failure
foreach ($case in 'live','templates','layouts','snap','typography','style_transfer','search','commands','gesture','library','data','project_views','project_selection','recovery') {
    python -B "tests/${case}_win32.py" build-m6/simple-studio.exe
}
foreach ($case in 'hot','debug','schema','replace') {
    python -B "tests/${case}_win32.py" build-m6 "$env:STUDIO_PYTHON_HOME/python.exe"
}
~~~

### 源码编辑器的语言服务

在启动 Studio 前，将所需环境变量设为可信的本地可执行文件绝对路径。C++ 用 STUDIO_CLANGD，Python 用 STUDIO_PYRIGHT，Lua 用 STUDIO_LUA_LS。服务独立安装，不随 Studio 发布。只为可信工程启用，语言服务可读取工程和导入依赖。项目与源码窗口打开的编辑器继承当前项目根目录。按 Ctrl+J 查询匹配前缀的标识符，首项写入文档，候选列在顶部。F12 定位首个项目内定义，跨文件时新开编辑器。服务返回项目外的首个结果时会报告错误。

复用框架 SubProcess、TaskScope、主线程完成通知及现有编辑器文档。tools/source_service.py 负责一次标准输入输出语言服务请求的协议交互，使用当前草稿和其他文件的磁盘版本。等待期间可继续输入，版本或光标变化会取消应用结果。单次查询限时十秒。未配置服务时保留文件内索引。未实现常驻服务、跨窗口共享草稿、代码片段或外部服务批量改写。

Windows 11 x64、150%，Studio d81fd9e 加本次改动，libsimple 25bfeae3。设置上述三个变量后执行以下命令。测试按已配置的语言逐项执行，桌面回归在配置服务时自动加入此用例。

~~~powershell
python -B tests/language_server_win32.py build-m6 "$env:STUDIO_PYTHON_HOME/python.exe"
~~~

实测 clangd、basedpyright 和 Lua Language Server。三种语言均从未保存的 s.ampl 补全为 s.amplitude，保存后按 F12 跳到各自模块，插入下划线后保存并核对字节位置。C++ 头文件包含两个同名字段和中文注释，跳到第二个结构体。实看高亮、行号、候选、定义位置状态、键盘焦点和目标插入点。修复首轮请求早于依赖解析以及盘符冒号编码导致的错误定位。复跑查找替换、脚本调试实窗及 Studio CTest 11 项。

### 画布面板状态、控件图标与属性行

Windows 11 x64，MSVC Release，150% 桌面。基于 Studio e05fa4d、libsimple 25bfeae3 加本次修正。用同一份 examples/selection/Main.gui 副本在深浅主题中从源码进入画布，再切到拆分、画布、属性和源码。纯画布折叠停靠区，项目、大纲、属性按钮取消高亮，布局配置保留。点击侧栏面板回到拆分视图。问题按钮执行下一处问题命令。

实看工具箱下拉项、选中勾号、按钮命中、控件树和属性区。下拉列表在 18 dp 图标栏内使用 17 dp 字形，Button、FlyoutButton 和 HyperlinkButton 在默认窗口下可同时看全。属性分类留出 104 dp，容纳三字选项和展开按钮。框架 PropertyGrid 表格模式的枚举和文本编辑器使用相同内边距、字号，属性名垂直居中。project_views_win32.py 通过实窗像素检查面板高亮、属性名、Stretch 和下拉箭头的位置，project_properties_win32.py 同时检查普通值和展开的四边距。长属性名在窄栏继续使用原有滚动显示。

工具箱单行文字启用 TextBlock 的 CenterInk，按实际字形边界居中，避免行框中预留的下伸空间影响对齐。ComboBox 的勾号上下端点到行中心等距。原先 29 dp 行高在 150% 下是 43.5 个像素，改为 28 dp 后，100%、125%、150%、175%、200% 下的行高都为整数像素。未改变正文的默认基线。

150% 实窗按各区域与底色的灰度差大于 64 的首末像素行取中点。深浅主题下 Button 勾号、图标与文字的纵坐标均为 433，FlyoutButton 图文均为 475.5，HyperlinkButton 图文均为 517.5。检查下拉展开、选中、Esc 关闭、模板键盘筛选和回车插入，未见裁切或遮挡。实窗回归允许同一行中心相差至多一个物理像素。studio_toolbox_alignment 使用实际工具箱行及图标字体离屏渲染九个中英文标签，按透明度通道大于 80 取边界。上述五档缩放的 45 组图文最大偏差为一个物理像素。仅 150% 使用实际桌面。

~~~powershell
$exe = "build-m6/simple-studio.exe"
ctest --test-dir build-m6 -R studio_toolbox_alignment --output-on-failure
python -B tests/project_views_win32.py $exe
python -B tests/project_properties_win32.py $exe build-m6/simple-i18n.exe
python -B tests/project_design_win32.py $exe
python -B tests/templates_win32.py $exe
~~~

## 工作台源码编辑

[多语言编辑与代码智能](m46-windows.md)说明多行缩进、折叠、配对括号、脚本和原生代码语言服务、正则批量替换、组件导入与重命名。

## 工作台调试

[一体化调试](m47-windows.md)介绍 Python 和 Lua 同步动作、外部原生调试、版本化问题和运行时控件检查。
