# S16 选区属性与样式来源

从 Studio 仓库根目录启动示例。下面的命令用临时副本保护原文件，关闭 Studio 时一并移除练习副本。

```sh
(
  sample=$(mktemp -d) || exit 1
  trap 'rm -rf -- "$sample"' EXIT
  cp examples/selection/Main.gui "$sample/"
  ./build/simple-studio --project "$sample" --entry Main.gui
)
```

按 **Shift+F9** 进入设计模式，选择画布或左侧树中的控件。右下角「属性与绑定」列出当前选区可写的属性，包括还未在源码中声明的属性。本地声明集中在「本地」分组。用 **F6** 在筛选框与当前行之间切换，**Shift+F9** 返回源码。

## 修改实例与共享样式

1. 选中 Apply，输入 `fontsize`。名称筛选忽略英文大小写，分类可选全部、本地、布局、样式、附加和常规。「本地」只显示选区中至少有一个本地声明的属性。
2. Apply 的字号由共享样式提供 16，实例覆盖为 20。把数值改为 22，按 Enter，只有 Apply 变化。按 Ctrl+Z 可撤销。
3. 再选 Apply 的 FontSize，点「重置」。本地声明被移除，两个按钮一起使用共享字号 16。来源行显示「2 处」和当前生效的样式层。
4. 点「定位」回到源码，选中 `ActionStyle` 内的 `FontSize` 属性名。将其值改为 18。按 Shift+F9 重回画布，检查两个按钮的字号。用 Ctrl+S 保存，重新打开后复核。
5. 按住 Ctrl 点击另一个按钮，筛选 `Width`。原宽度为 160 和 120，面板显示「混合值」。输入 146 后按 Enter，两处声明一起修改，保持多选。一次撤销或重做覆盖整个批次。

| 值类型 | 编辑方式 |
| --- | --- |
| 数值 | 在值单元格中输入数字，由正式属性转换和布局约束校验 |
| 布尔、已登记枚举 | 选定后直接写入文档草稿，枚举名来自反射常量 |
| 颜色 | 输入十六进制颜色或打开 RGBA 色板。在色板中可粘贴 HEX，应用后检查文档草稿 |
| 边距与内边距 | 展开行后分别编辑左、上、右、下，或直接输入逗号分隔的值 |
| 其他静态值 | 使用值类型的文本格式，字符串不带源码引号 |

## 来源和编辑边界

- 设计模式从框架的控件目录取公共属性。相同名称还需相同的属性定义或已知且相同的值类型。批量修改沿用 `UiSourceBuffer::set_node_literals`。重置在临时文档逐项移除，全部成功才一次写入草稿。没有本地声明的节点不需要重置。
- 「混合值」比较本地声明原文和有无覆盖。多选只统计本地声明，只有单选并能唯一对应画布实例时才解释实际样式链。来源取自本次挂载的 NativeGui 诊断快照，按实际应用顺序展示，包含被覆盖的贡献。
- 共享样式的影响数量只统计当前预览中最终采用该声明的有源码身份的节点，未加载的页面、被覆盖的实例及框架内部子控件不计入。定位按投影文件、行、列和属性名核对。没有可靠位置的来源不提供跳转。普通直接属性仅显示声明信息。
- 设计模式保护表达式、重复声明和动态结构。绑定可从单一声明定位回源码。共享样式在源码编辑，设计面板的「应用」只改选中实例。原有源码模式继续提供[项目引用与配置编辑](s3-properties.md)。Ctrl+R 选中资源后回到源码模式。
- 低高度窗口自动缩短上方画布以保留属性编辑和操作区。过长的名称与来源可滚动查看。

## Linux X11 复跑

2026-12-25，Studio 基于 `1a69a5e` 加 S16 工作区修改，libsimple `b9087980`，本地源码联编 Release。沿用 [S13 构建环境](s13-linux.md)。

```sh
cmake --build build -j 6
ctest --test-dir build --output-on-failure
xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96" \
  python3 -B tests/designer_x11.py build/simple-studio --light --dpi 192
```

[命令测试](../tests/design_tests.cpp)覆盖异类控件交集、混合值、类型化写入、绑定保护、失败原子性、过期版本及撤销。[窗口测试](../tests/designer_x11.py)的 `selection` 用例覆盖共享字号、双控件宽度、颜色、撤销、重做和保存重开，`resources` 用例覆盖绑定只读及回到项目引用。可给最后一条命令追加 `--case selection` 或 `--case resources` 单独复跑。

**验收结果**　Linux X11／Xvfb 的源码联编 CTest 13/13 通过，耗时 136.89 秒。新增的绑定只读断言另在 96 DPI 深色下复跑通过。192 DPI 浅色复跑全部六个设计器用例通过。实际检查了默认和 920 × 560 dp 窗口、筛选焦点、列表选中状态、预设与颜色浮层、操作按钮和跳转后的源码选区。未验证 Windows、原生 Wayland、独立安装包或实体显示器。
## M16 Windows 验收

以 Studio `b9a2934` 加本阶段改动和 libsimple `3db895ca` 联编，在 Windows x64、150% 缩放的交互式会话复跑。

```powershell
ctest --test-dir build-m6 -R '^studio_design_commands$' --output-on-failure
python -B tests/project_design_win32.py build-m6/simple-studio.exe
python -B tests/project_properties_win32.py build-m6/simple-studio.exe build-m6/simple-i18n.exe
python -B tests/project_selection_win32.py build-m6/simple-studio.exe
```

四组检查通过。设计和源码共用一个 PropertyGrid，切换后分别展示选区操作或项目引用。实看深色设计画布选区与两列属性表、浅色重置后的样式链。筛选框、F6 焦点、名称格高亮、混合值提示、分隔线和操作区在默认 1080 × 740 dp 窗口可辨认，长名称按控件宽度裁切并可滚动。Ctrl 多选后宽度 160 和 120 同时改为 146，保存后一次撤销并保存恢复原始字节。重置字号 20 后显示共享字号 16，定位回样式定义。属性面板测试覆盖深浅两套主题和配置冲突。未用此记录替代其他 DPI 或干净系统验收。

## M28 选区属性复用

在拆分设计中从视图菜单选择「选区属性操作」，也可按 Ctrl+Alt+A。属性分类新增表达式和会话收藏。可复制当前静态属性或共同的本地样式，粘贴时检查所有目标是否可写，保留表达式。对齐命令同时写入水平和垂直属性，使用框架 Start、Center、End 语义。粘贴与对齐均通过 UiSourceBuffer::set_node_literals 一次提交，可整体撤销。

Windows x64、150% 下运行 `python -B tests/style_transfer_win32.py build-m6/simple-studio.exe`。实看命令输入、选中项和属性列表，复制首个按钮的本地字号到第二个按钮后保存，测试右下对齐并撤销，文件逐字节恢复。属性收藏和复制值只在当前工作台会话有效。

### 选区属性的专用操作和历史

Ctrl+Alt+A 提供标题、副标题、正文、注释的字号和字重组合，常用字体族、符号、图片缩放及项目主题中可用的图片资源。兼容的静态字段支持多选。图像来源使用资源表达式，修改已有绑定请进入绑定面板。会话中记录最近 32 个不同的静态属性和值，选择“历史”将对应值应用到兼容选区。自动记录以设计提交时的主选区为准，不采集脚本运行数据。

Windows 11、150% 实跑 `python -B tests/typography_win32.py build-m6/simple-studio.exe`。检查标题字号和字重、候选面板、旧字号复用及两次撤销的原文一致性。

复测以 Studio f1cc671 加图片缩放修正、libsimple 25bfeae3 为基线。移除框架不接受的 Fill，保留 None、Uniform 和 UniformToFill。上面的实窗测试还通过大纲选择按钮、图标和图片，输入筛选词并按回车。实看 Consolas、星形、图片选框和属性面板，确认主题资源写为 resource("tile")，左右两端均显示测试图颜色。六次撤销后文件与原文逐字节相同。

### 属性表单行编辑与枚举候选

普通文本在单元格内输入，按 Enter 或移走焦点提交到文档草稿，按 Esc 恢复原值。未声明的尺寸显示 Auto。输入时占位提示消失，属性名、编辑区和下一行保持原位。普通文本和枚举不展开行内应用、取消按钮。面板底部保留原有操作区，颜色、四边距等专用编辑器保留显式操作。

Windows 11 x64，MSVC Release，150% 桌面。基于 Studio e05fa4d、libsimple 25bfeae3 加工作区修正。运行以下实窗测试。

~~~powershell
$exe = "build-m6/simple-studio.exe"
python -B tests/property_table_win32.py $exe
python -B tests/project_selection_win32.py $exe
python -B tests/project_views_win32.py $exe
python -B tests/project_properties_win32.py $exe build-m6/simple-i18n.exe
python -B tests/project_design_win32.py $exe
~~~

深浅主题均通过。用 selection 示例副本移除显式高度，实看 Height、MaxHeight 和 MaxWidth 的属性名、Auto、光标和选中底色。Esc 取消 75 后输入 85，分别用回车和失焦提交。数字锁开启时主键盘回车正常提交。展开 Visibility 时选区和说明跟随当前行。纯文字候选从 40 dp 改为 28 dp，实看勾号、三项文字与弹层边界，按 Esc 关闭，再展开并点击 Hidden。提交后属性移入本地分组，选中项完整可见。保存后核对声明，单次撤销再保存，与初始文件逐字节一致。同步复测混合值批量写入与撤销、样式定位、四边距、画布操作及源码属性编辑。本次实窗只覆盖 150%。
