# M2 可视化设计与多文件组件

在 Linux X11 工作台中，按 **Shift+F9** 打开或关闭设计模式。左侧是工具箱和当前文件的控件树，右侧始终预览项目入口，下面保留源码和属性。先将示例复制到可写目录，避免保存练习时改动仓库。

```sh
example=$(mktemp -d)
cp examples/designer/*.gui "$example/"
./build/simple-studio --project "$example" --entry Main.gui
```

## S14 画布操作

| 操作 | 用法 |
| --- | --- |
| 找控件 | 在左上角输入类型名或分类，方向键选中后按 Enter。列表仅包含已注册且可创建的类型。收藏排在最前，指定 `--workspace` 后随工作区保存。 |
| 添加 | 选中容器后点「添加」，也可按住「拖入画布」拖到目标位置。插入线标记顺序，轮廓标记目标区域。 |
| 移动与调整 | 拖动单个静态控件，或用「上移」「下移」调整顺序。拖右边、下边或右下角的控制点调整尺寸。状态行显示父级实际分配的 dp 尺寸及最小、最大值。 |
| 查看布局 | 拖动时查看父容器内容区、裁剪边界、与同级控件的对齐线及间距。辅助线不写入源码。用中键拖动平移，Ctrl+滚轮或加减按钮缩放，点百分比回到原点和 100%，点「适应」查看整页。 |
| 选择 | 单击控件或树行。Ctrl+单击切换多选，Alt+拖动框选完整落在框内的子树，Backspace 或「父级」上移一级。多选时状态行显示数量，源码跟随主选项，[S16 属性面板](s16-properties.md)显示选区公共属性。 |
| 编辑 | 画布或树获得焦点后，Ctrl+C 复制，Ctrl+V 粘贴到选中容器，Ctrl+D 在父级追加副本，Delete 删除，Ctrl+Z／Ctrl+Y 撤销或重做。结构剪贴板仅在当前工作台内共享，源码编辑器继续使用系统剪贴板。 |

顺序容器只调整子项顺序。Grid 根据实际轨道设置行列，拖控制点修改跨度。Canvas 使用局部坐标，只有该布局写入 `Canvas.X` 和 `Canvas.Y`。不合法的嵌套、动态子树、无法确定父级或过期的布局不会产生部分编辑。复杂操作先在临时文档执行，再按原版本提交一次替换，和手写源码共用撤销历史。

## S15 实例、定义和新文件

1. 在示例中单击 General，查看 `Caption.title`。第一个实例覆盖为 `"General"`，第二个继承 `"Playback"`。点击「定义」或按 F12 进入 `Caption.gui`，Alt+B 回到调用点。一个声明对应多个实例时会一起高亮，避免拖动某个实例误改共享布局。
2. 选择「当前实例」只修改调用处。选择「共享默认」后输入带引号的 `"Music"`，点「应用」会打开并修改定义。返回后第一个标题仍为 General，第二个变为 Music。必填参数没有可直接改写的默认值。输入框使用 `.gui` 表达式语法。
3. 选择 Choose，输入新组件名，点「提取」检查新增导入、原调用位置和新文件内容。重选其他节点取消，点「确认」生成草稿。支持提取能通过框架静态检查的非根子树。名称使用字母、数字、下划线，需符合声明语法且没有同名组件或文件。
4. 在原文档中撤销或重做，未保存的新文件会随导入一起移除或恢复。一次只保留一笔待保存提取，新文件这时可查看，保存后可独立编辑。其他文档各自保留原有历史。启用工作区时，已成功备份的提取随调用方一起恢复。
5. Ctrl+S 先检查调用方的磁盘版本，再按目标必须不存在的条件创建组件，最后按原版本保存调用方。冲突时核对提示中的文件名，保留草稿并先处理磁盘差异。每个文件单独原子发布。如果创建成功后调用方发生竞争或写入失败，新增文件会保留，调用方仍为草稿。撤销不会自动删除已发布的文件。手工增删导入后保存并按 F5 重建索引。

画布只读取已索引的项目草稿。导入失败会显示路径和行列，手动改动依赖图后先保存并按 F5。业务控件、资源及样例数据由项目提供，内置画布无法挂载时仍可通过树选择静态声明并编辑源码，按 F7 使用指定的[项目预览宿主](s2-project-preview.md)。宿主独立运行，按 Shift+F7 停止。预览不写入磁盘项目。

## Linux 验收与复跑

2026-12-25，Studio 基于 `d6dc643` 加 M2 工作区修改，libsimple `3b423e42`，simple-music `8a7c3f5`。Studio 使用本地框架源码、Ninja 和 Release。下列命令在仓库根目录运行，构建配置见 [S13](s13-linux.md)。跨进程测试使用默认的短临时目录，避免 Unix 域套接字路径超限。

```sh
cmake --build build -j6
ctest --test-dir build --output-on-failure
xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96" \
  python3 -B tests/designer_x11.py build/simple-studio --light --dpi 192
```

播放器联调单独运行。先按播放器仓库说明构建启用 Studio 支持的 `music-studio-preview`，把下面的宿主路径替换为实际构建位置。测试只复制页面到临时目录，不启动播放器主程序，不接触用户设置。

```sh
xvfb-run -a -s "-screen 0 3000x2000x24 -noreset -dpi 96" \
  python3 -B tests/designer_x11.py build/simple-studio --case music \
  --music-project ../simple-music/assets/native \
  --music-host ../simple-music/build/music-studio-preview
```

| 核对对象 | 实际检查 |
| --- | --- |
| [源码命令](../tests/design_tests.cpp) | 固定导入、缺失和循环定位、非法嵌套、移动、同级排序、Grid 行列与跨度、Canvas 坐标、尺寸约束、过期版本、提取预览与撤销。 |
| [X11 工作台](../tests/designer_x11.py) | 在单页示例中添加嵌套容器，跨容器移动，调整到 174 × 44 dp，测试多选、框选、批量删除、复制、重复、撤销与重做，保存重开后核对源码顺序和实际命中。另测双实例默认值、返回调用处、工作区恢复及调用方外部修改。在 920 × 560 dp 下确认「提取」可操作，菜单栏不再重复文档名，Ctrl+J 补全和 Ctrl+R 资源搜索仍可用。 |
| 播放器设置页 | 将第一个语言按钮的实例宽度从 80 调到 94，共享默认宽度从 76 调到 84，分别按字节核对源文件。提取输出设备标题，撤销与重做，使用真实宿主预览草稿。强制结束宿主后模拟目标文件抢先创建，确认未覆盖，解除冲突后保存、重开并预览。内置画布缺少 `settings.group`，完整页面使用业务宿主。 |
| Studio 自身 | 复制 `Workbench.gui` 及其预览配置，打开设计画布，在共享标题容器添加按钮再撤销，定位 Shell 并使用 F7 预览。独立页面没有 C++ 控制器动态填入的项目、文档和属性内容，无法从静态画布定位这些运行时对象。 |

工作台中各个读取预览配置的编译单元统一启用 JSON 源位置记录，避免同一个内联解析函数在资源搜索和设计画布间返回布局不同的对象。

最终源码联编 CTest 13/13 通过，耗时 127.35 秒。Linux X11／Xvfb 的 96 DPI 深色与 192 DPI 浅色均跑通设计器和播放器用例。本轮不含 Windows、原生 Wayland、实体显示器和 M2 安装包验证。

## M18 文档视图与间距

工具栏的「设计」扩展画布并保留控件树，「拆分」同时显示设计器和 Dock 工作区，「源码」收起画布。Shift+F9 在源码和拆分间切换。在完整画布上打开属性会回到拆分。选择单个行、列、网格或换行容器后，画布右下角的间距按钮按 1 dp 调整子项 Gap。表达式和动态节点受来源权限限制。选中普通子项后拖动右边、底边或右下角手柄可调整尺寸。Grid 中的手柄沿用轨道和跨度语义。

基于 `f953586` 和 M18 改动在 Windows x64、150% 缩放的 Release 构建检查。运行以下脚本时保持桌面可交互。

```powershell
python -B tests/project_views_win32.py build-m6/simple-studio.exe
python -B tests/project_design_win32.py build-m6/simple-studio.exe
python -B tests/project_selection_win32.py build-m6/simple-studio.exe
```

两套主题的视图切换、结构编辑、动态拒绝、样式定位和多选回归通过。真实窗口中 Gap 从 10 调到 11，拖动右下角将按钮从 160 × 40 改为 200 × 60 dp。切回拆分和源码后仍选中同一按钮。保存后两次撤销再保存，文件恢复原始字节。实看完整画布、选区手柄、工具栏高亮和源码区。发现浅色 920 dp 窗口的关闭文字裁切，收窄视图按钮后复查完整显示。未覆盖其他平台。

## M21 实例事件与提取发布

在拆分视图选中组件调用，上方输入栏设置实例覆盖值或共享默认值，右侧「事件」列出定义内 emit 转发的事件及项目命令。命令从 arg0 起按顺序接收参数，同名事件只使用各处均可提供的参数。类型由实际宿主验证。保存提取前可在差异中检查新增导入和资源登记。存在 assets.json 时按相同的逻辑路径和源路径加入 files，同名路径已映射到其他文件时停止。三个文件独立保存，清单保存失败会提示已创建的组件，调用方仍是草稿。自定义资源映射需人工核对。

基于 Studio 6a5a90d 和 libsimple 753ccb9d，Windows x64 Release、150% 缩放。源码快照布局变化后需重建所有消费者。首次漏编 studio-design-tests 导致异常退出，重新构建后 11 项 CTest 全部通过。复跑使用同一构建的宿主和 DLL。

```powershell
ctest --test-dir build-m6 --output-on-failure
python -B tests/project_components_win32.py build-m6/simple-studio.exe build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe
python -B tests/project_events_win32.py build-m6/simple-studio.exe build-m6/_deps/libsimple/tools/simple-app-host/simple-app-host.exe
```

两组实窗通过。临时计数器复用 Action，第一处绑定 Chosen、撤销重做并覆盖 label，保存重开后定位定义。另提取标题，确认撤销未写清单或新文件，重做保存后以 Lua 宿主实跑。Next 不改变计数，Add 使 0 变成 1。实看浅色事件菜单、输入焦点、实例覆盖、定义、深色差异和运行画面，鼠标和回车均能完成操作，菜单和差异内容可读，实际应用两个按钮均完整显示。截图在构建目录复跑生成。

## M26 画布导航和拖动复制

选择画布控件后，0 恢复实际尺寸、1 适应画布、2 缩放到当前控件。空格加拖动平移，Ctrl 点击保持多选，Ctrl 从控件内部拖到目标位置复制，拖动尺寸手柄仍调整尺寸。复用 UiSourceBuffer 的复制、粘贴和排序，在临时候选文档处理目标布局，最后写回一次。动态或组件子树仍按框架合同拒绝复制。

Windows x64、150% 下运行 `python -B tests/gesture_win32.py build-m6/simple-studio.exe`，并复测 project_selection_win32、project_views_win32 和 studio_design_commands。初次放大时右侧手柄裁切，改为同时更新缩放和偏移，复看 445% 时左右手柄均可见。复制后的控件名独立，一次撤销并保存后源码逐字节恢复。

## M27 控件库和项目组件

活动栏立方体（Ctrl+Alt+K）打开组件索引，四格图标（Ctrl+Alt+L）搜索可创建的框架控件。默认进入拆分设计，选择静态父容器后按 Enter 添加。控件使用正式工厂的内容检查，组件使用 UiSourceBuffer::insert_component。列表列出定义、引用、输入与事件数量。必填输入优先沿用当前文件同组件的首个同名字面量，无样本时以空字符串尝试，非文本输入仍需核对。已有控件工具箱继续负责分类、收藏和拖动。

Windows x64、150% 下运行 `python -B tests/library_win32.py build-m6/simple-studio.exe`。实看搜索框、选中项、组件参数和引用位置。通过真实工作台插入导入的 Heading 及 TextBlock，分别保存、撤销、保存，原文件逐字节恢复。长列表的控件默认截断提示仍为英文。暂未提供每项的实时缩略图。
