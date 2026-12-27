# M44 属性表与工作区

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

Studio e7a2523 加本次改动，libsimple 570b833d、d207b5d5。Windows 11 x64，MSVC Release，144 DPI。工作台使用同一 PropertyGrid，工作区分别保存控件收藏、属性收藏、折叠分类和名称列比例。

## 使用

- 在紧凑属性表中拖动名称右缘的短柄。拖动期间当前行预览，松开后所有行同步。设计选区中本地声明请求粗体，最终字重取决于已注册字体。属性的本地声明与框架默认值不同是两个概念。
- 点击分类标题切换折叠。设计面板搜索或选择子集时临时展开命中的组，清除筛选后恢复。选区属性命令可收藏当前属性。
- F6 从筛选框进入匹配项。普通数值框用上下键调整草稿，按 Enter 或离开编辑器提交，Esc 取消。来源声明步长和范围时遵循该约束，缺省步长为 1。没有从布局实测尺寸推断任意属性的合法范围。

## 复跑

按 [M43](m43-windows.md) 准备构建树。以下命令从 Studio 根目录运行。使用独立桌面的窗口消息和 PrintWindow，未切换前台。

```powershell
cmake --build build-m6 --target simple-studio studio-design-tests studio-toolbox-tests -j 1
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
python -B tests/isolated_win32.py tests/property_state_win32.py $exe build-m6/m44state
foreach ($suite in 'property_table','project_selection','project_editing','style_transfer','project_views') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" $exe
}
```

## 结果与限制

- Studio CTest 12/12，以上六组离屏用例通过。曾因分隔条抢焦点导致滚动和捕获取消，改为拖动不抢焦点。实看两种主题，拖动时短柄高亮，松开后名称比例从 42% 增至约 52.8%，值列边缘对齐。长名称受列宽限制，视口边缘可见部分行，焦点值与下方说明分离。
- 收藏 FontSize 并折叠本地组，重开后核对工作区状态。搜索 Width 后本地项可见，F6 焦点框清晰。上、上、下三次步进后，深色 160 变为 161，浅色 160.25 变为 161.25。提交前磁盘文件未变，保存后只有宽度字面量改变，一次撤销再保存恢复原始字节。
- 框架的单精度值曾被转换为整数，修正后源码又出现多余的小数尾缀。改为按实际精度生成数字文本。框架 reflection_inspector_source、native_gui_source 和 native_gui_designer_document 通过，core_tests 的 value-interpretation 组 26 例 338 项断言通过。公开声明由 Clang 和 MSVC 检查。并行复制 DLL 曾失败，串行构建通过。
- 本轮未实测全部专用编辑器、连续跨行键盘编辑、共享样式提取和集合编辑。独立桌面不证明前台切换与真实系统悬停。截图、日志和临时副本按 [验证产物](../README.md#验证产物) 清理，复跑生成。

## 命名样式

Studio ba5a1e3 加本次改动，libsimple 9535ab85。先重建全部使用源码快照的程序。按上节准备环境，在独立桌面复跑。

```powershell
cmake --build build-m6 --target all
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
python -B tests/isolated_win32.py tests/named_style_win32.py $exe build-m6/m44styles
python -B tests/isolated_win32.py tests/style_transfer_win32.py $exe
python -B tests/isolated_win32.py tests/structure_commands_win32.py $exe build-m6/m44tree
```

在设计视图选择单个静态控件，用 Ctrl+Alt+A 打开选区属性。未引用样式时，“提取共享样式”把当前控件的本地字体、边框宽度和颜色移到本文件新样式中。输入名称后按 Enter。已有样式可通过“应用样式”关联，保留本地覆盖。“更新共享样式”把本地外观写回定义并移除这些覆盖，会影响其他引用方。“解除样式关联”删除 Style 声明，保留其他本地值。用“样式定义”和“样式引用”进入源码。

- 样式由框架正式解析器提供作用域和属性范围。组件内定义遮蔽同名文件级定义。模型测试拒绝名称冲突、错误名称和覆盖表达式，验证同名局部样式更新未改全局定义，撤销恢复原始字节。
- 深浅主题中从 Apply 提取 Card，保留独立注释，撤销、重做、保存后逐字节比较。Revert 应用 Card 后保留字号 24，更新共享定义后两个按钮都显示为 24。解除关联后第二个按钮恢复默认外观，撤销后引用列表列出两处，回车定位到第一个 Button。曾因命令匹配顺序误执行解除操作，修改命令名后复验通过。实看弹层、输入焦点、控件树、画布、引用列表和源位置高亮。
- 首次只构建设计测试时，原工程索引测试程序仍按旧快照布局读取，重建全部目标后 CTest 12/12。首次浅色样例的蓝底深色文字对比不足，测试输入补充白色前景。工作台不会自行更改用户颜色。
- 范围限同文件、单个静态控件和直接的 Style 字符串引用。未扩展跨文件引用、自动选择器、交互样式及条件块的编辑。未把普通态结果计为所有交互状态通过。

## M44.2 交互样式与真实颜色

Studio 3723f2d 加本节变更，联编 libsimple 35b1f708。Windows 11 x64，MSVC Release，144 DPI，独立桌面。框架工作区另有未提交的三维图表和文件选择器改动。

在拆分或设计视图选中单个静态控件，打开“选区属性”。输入“预演悬停”“预演按下”“预演焦点”“预演禁用”“预演错误”或“预演普通”。切换按钮、开关、单选与复选框还可用“预演选中”。预演只改变当前控件的样式求值。不会触发业务动作或改写绑定，不显示真实输入产生的焦点环和勾号。切换选区或选择“结束预演”恢复实际状态。

用“编辑焦点样式”等命令选择同文件中的命名颜色样式，或解除当前状态关联。普通 Style 和其他状态保留。颜色仍服从本地值优先规则，需先重置挡住状态色的本地属性。状态不接纳字号及边框宽度。若共享样式已有同文件直接交互引用，工作台拒绝将字体或边框宽度写入该样式。跨文件和自动选择器引用暂不在该检查内。

```powershell
cmake --build build-m6 --target all
ctest --test-dir build-m6 --output-on-failure
foreach ($name in 'state_style','named_style','canvas_arrange') {
    python -B tests/isolated_win32.py "tests/${name}_win32.py" build-m6/simple-studio.exe "build-m6/p1/$name"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
```

- 初次搜索 Focus 时所有选项的说明都带 Focused，回车错误关联 Base。将状态字段保留在面板标题，候选仅列名称和作用域。重跑写入 Focus，撤销还原原始字节，重做保存后重启仍显示目标色，解除只移除 Focused。
- 深浅两种主题下实看筛选焦点、回车选择、树与源码联动、画布手柄和状态栏。最初设计选框填充使底色偏蓝。框架修复后在按钮内部逐项核对七种颜色，普通、悬停、按下、焦点、禁用、错误、选中均符合声明。文字及边缘清晰，切换到其他控件后原按钮恢复普通底色。未把预演当作真实设备输入。
- 重跑既有样式提取、字号覆盖、更新、解除、撤销和引用定位，以及画布多选排列与工作区恢复，两个主题通过。Studio CTest 12/12。框架新增 33 项断言通过，运行时 UI 与其他任务并行时出现超时，单独复跑 17.32 秒通过。普通交付回归复跑 CTest 12/12，核验 Studio 和 SDK 两份归档。

## M44.1 连续键盘编辑和格式错误

Studio df5c4c8 加本次改动，libsimple 1e172110，Windows 11 x64、MSVC Release、144 DPI。设计视图在筛选框按 F6，等待当前来源就绪后聚焦匹配属性。Ctrl+F6 提交并进入下一个可编辑项，Shift+F6 回到上一个可编辑项。以提交前的可见次序为准，跳过只读、折叠和筛除行，到边界停止。输入法组合和未完成的枚举选择需先结束。普通单行格式错误保留输入和焦点，其他来源拒绝仍显示完整说明。

```powershell
cmake --build build-m6 --target all -j 1
ctest --test-dir build-m6 --output-on-failure
foreach ($suite in 'property_keys','property_state','tree_reveal') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" build-m6/simple-studio.exe "build-m6/p1/$suite"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
python -B tests/isolated_win32.py tests/property_table_win32.py build-m6/simple-studio.exe
```

- 深浅主题独立桌面窗口筛选 Max 后紧接 F6。输入 bad 后曾出现英文未注册类型提示并挤动下一行。改为值右侧显示红底白字“格式错误”，目视检查光标、选中底色、右侧短柄、两行边缘和错误文字，逐像素比较分类及两行名称区，无位移。修正后 MaxHeight 从 70 改为 75，MaxWidth 从 200 改为 210，焦点回到首行，保存和两次独立撤销逐字节通过。
- 复验列宽、步进、分类、枚举、空值、失焦和只读草稿。Studio CTest 12/12。框架两个相关测试通过，公开头单独用 Clang 检查通过，既有 i18n 警告仍在。尝试单独用 Clang 编译整个设计测试时，缺少目标宏且有 Catch 断言和 MSVC 标准库的编译错误，测试程序实际由 MSVC 构建。并行部署 DLL 曾冲突，串行复跑通过。尚未逐类验证复合编辑器间的键盘切换。

## M44.4 静态表格列、菜单和页签

同 [空白页](m43-windows.md) 的构建与桌面。框架按正式控件类型限制子项，工作台沿用选区属性、控件树和属性表。用控件库插入“数据表格”“分页视图”或“文件菜单”。选中父控件，打开选区属性，按标题、字段或键定位“编辑第 1 项”等命令。“追加集合项”使用当前目录指定的类型。表格自动选择未使用的正整数列号，默认字段暂取相同数字，仍须按实际模型设置 Field。页签使用未用的 pageN，菜单项使用“新命令”。

```powershell
python -B tests/isolated_win32.py tests/collections_win32.py build-m6/simple-studio.exe build-m6/p1/collections
python -B tests/isolated_win32.py tests/property_keys_win32.py build-m6/simple-studio.exe build-m6/p1/property_keys
```

- 深浅主题分别追加第 4 列、第 3 页和第 3 个菜单项，选择第一项在属性表修改 Title、Header、Text，保存并按次撤销到空白页面。检查原文、生成键、画布列头与页签、树选中项、列表和焦点。菜单项以树、源码、属性表为准，设计画布不执行菜单命令。首次按固定坐标点击页签父行时列表已滚动，改用树左键回父级。复跑键盘焦点与格式拒绝通过。
- 框架源码与设计文档测试均通过，覆盖六类集合的子项拒绝、模板原子性和重排。Clang 检查公开头，MSVC 构建。运行时对键重复、字段类型和模型的接纳仍以实际页面为准。暂未验收 ComboBox 数据选项、树与列表模板、图表系列以及集合项跨宿主复制后的键冲突。

## M44.1、M44.4 复合属性和集合收尾

Studio cff0339 加本节改动，libsimple 33888cb6、c803492c 及四边布局调整。Windows 11 x64、144 DPI，MSVC Release。使用独立桌面创建真实窗口并检查客户区。为避免平行部署同一 DLL 发生共享冲突，首次全量联编可用单任务。

```powershell
cmake --build build-m6 --target all -j 1
ctest --test-dir build-m6 --output-on-failure
$exe = 'build-m6/simple-studio.exe'
foreach ($suite in 'series','editors','collections','property_keys','property_state','structure_commands','named_style','state_style') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" $exe "build-m6/m44check/$suite"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
foreach ($suite in 'project_theme','typography','project_selection','property_table') {
    python -B tests/isolated_win32.py "tests/${suite}_win32.py" $exe
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
python -B tests/isolated_win32.py tests/project_events_win32.py $exe build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe
python -B tests/isolated_win32.py tests/project_properties_win32.py $exe build-m6/simple-i18n.exe
python -B tests/isolated_win32.py tests/project_resources_win32.py $exe build-m6/simple-i18n.exe
```

- 属性名按控件目录的类型化默认值比较。显式写入默认值仍归本地组，已知相等时不加粗。默认值未知的本地声明保留强调。单选页脚显示来源、常用格式或反射类型。实测列宽拖动、分类恢复、数值步进、枚举勾选与 Esc、混合值写入两项后一次撤销、单项重置和来源跳转。
- 筛选 Padding 后 F6 原先只选中折叠行。现在自动展开并进入左侧，通过 Tab 依次填入 6、8、10、12，Enter 写回一笔。渐变属性原先在解开可选值后丢失文本转换，现能回读并从横向改为纵向。布尔候选选 False。深浅主题检查主焦点、四边标签、输入顺序、渐变方向与候选弹层。三次撤销后保存还原原文。
- 复验字体族、字号、字重、图标、图片、缩放和主题颜色。账本中修改 accent，查看按下和 Tab 焦点、切换深色并跳回引用。独立桌面跳过真实指针悬停。计数器在事件和绑定入口写入脚本动作和字段，在 Lua 应用点击后核对像素变化。另复跑共享样式提取、更新、覆盖和交互状态。
- [报表示例](../examples/collections/Main.gui)的选区属性可追加选项或系列，按编号搜索名称、稳定键、数值、颜色、类型、上移和删除。实测追加上周、重复键拒绝和原位修正、上移、删除、撤销。给支出折线追加收入柱形，设置 4、5、3。首次图例同色，调整后实看橙线和蓝柱，能辨认两条图例。示例的标题引用 Caption 并覆盖字号。选中 Border 可应用横向或纵向渐变画刷。
- 为树追加 RecordRow 行模板，为列表追加 NoRecords 空态模板，实看树缩进、滚动定位、属性、源码选区、焦点与重开画布。列表滚出首屏后使用方向键进入。复跑表格、页签和菜单三类子项。模板使用同文件已有组件，覆盖声明、保存及撤销，不证明业务数据源逐行实例化。静态选项用字符串键，图表使用从零开始等距的直角坐标系列，绑定表达式不改写。图表较宽时在纯画布看整图，拆分视图按视口裁切。
- Studio CTest 12/12。框架 native_gui_source、native_gui_designer_document、native_gui_runtime_ui 通过，MSVC 编译与 Clang 公开头检查通过，仍有既有 DLL 声明警告。第一次框架运行缺少 DLL，补入同批运行库目录后复验。未运行物理缩放矩阵或其他平台。

## M44.3 主题与资源目录

Studio 222b9a5 加本节改动，libsimple 17d9ef52。Windows 11 x64、MSVC Release、144 DPI。设计或拆分视图中，单选控件，点击属性面板的“主题”。搜索颜色、字体、图标、图片、主题文件、译文、共享组件或预览配置。选择“引用”可定位文件和行。组件定位到声明，预览配置打开 JSON，翻译项目仍用已有的资源与译文入口编译和定位。图片及图标选中后在值框右侧预览。用带引号的项目相对路径替换资产，点“应用”保存主题值。

“重命名资源”针对共享主题键。复用 UiSourceBuffer 的词法单元和源码事务，覆盖入口、主题 pages 所列页面及其导入，匹配样式与控件中的字面量调用。保留注释和无关文本。生成的主题与页面分别出现在文档标签中，逐文件撤销、核对及保存。关闭前应核对全部草稿，部分保存会暂时留下不匹配的引用。动态键、清单外页面、脚本以及翻译项目里的标识不自动改名。文件改路径使用资产替换，不移动磁盘文件。

### 复跑

从 Studio 根目录运行。安装到独立目录，使用 Windows 独立桌面上的实窗与 PrintWindow。自编辑用例的输出目录每次使用新名称。

```powershell
cmake --build build-m6 --target simple-studio studio-project-tests
ctest --test-dir build-m6 --output-on-failure
$out = 'build-m6/m44check'
cmake --install build-m6 --prefix "$out/install"
$exe = "$out/install/bin/simple-studio.exe"
python -B tests/isolated_win32.py tests/resource_catalog_win32.py $exe "$out/catalog-install"
python -B tests/isolated_win32.py tests/project_properties_win32.py $exe "$out/install/bin/simple-i18n.exe"
python -B tests/isolated_win32.py tests/project_resources_win32.py $exe -
python -B tests/isolated_win32.py tests/self_host_win32.py $exe "$out/self-install"
python -B tests/isolated_win32.py tests/project_theme_win32.py build-m6/simple-studio.exe
```

### 实窗与限制

- 深浅主题分别检索字体、英文译文、共享组件、预览配置、缺失文件和颜色引用。实看筛选焦点、候选高亮、样式及属性引用行号，Esc 返回画布，Enter 打开值框或配置。PNG 横图和 ICO 方图等比显示，焦点与输入值清楚，缩略图未遮挡下方应用按钮。用鼠标点击应用，将青绿色图块换成橙色，保存重开后核对画布颜色与树选区。
- 测试先重现另一页的本地资源已占用新键时仍生成草稿。将同名检查从入口扩展到每个列出的页面。再测主题键重复、引用页语法错误、另一页本地键遮蔽和导入缺失，均提示原因且未写盘。修复导入后，将 accent 改成 primary，核对深浅两组定义、命名样式、带注释的调用、另一页和导入组件。主题撤销重做后逐文件保存，原注释保留。
- 缩略图实测 PNG 和 ICO，未逐种验证其他格式。资源目录按当前预览语言和主题展示。窄标签组横向滚动时首个标签可能只显示尾部，可通过快速打开定位。独立桌面未测系统指针悬停。安装回归只覆盖本次受影响的工作流。
- Studio CTest 12/12。构建树复跑主题、属性与资源。安装版通过资源目录、属性编辑、翻译定位和自编辑撤销、重做、保存、重建与重开。原四边对齐用例仍按上下两排取样，曾把右侧标签测成偏离中心。按当前单排布局分别检查左、上、右、下，沿用原容差，深浅主题实看四个标签与数值均可辨认。
