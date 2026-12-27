# S5 真实项目集成

当前脚本的安装包、SDK 与输出目录要求见 [M50 复跑说明](m50-windows.md)。

## S5.1 在播放器设置页验证运行时定位

验收以 Studio `5c6e394`、simple-music `215e3ff` 加本轮变更为基线。Windows x64、150% 缩放、Release。Studio 用 MSVC 联编 libsimple `113b7bc0`，播放器用 WinLibs GCC 和本地已安装的 NativeGui SDK。两者通过 IPC 连接，各自使用独立的构建目录与运行库。

### 准备与启动

以下命令从 Studio 根目录执行，假定两个仓库相邻。先按各自的构建说明分别配置 Studio 的 `build-s1` 和播放器的 `build-native-gui/release`。在 Studio 开发环境完成工作台构建，再从具备播放器工具链的终端启动。播放器应能独立构建，SDK 需支持固定导入、声明身份与检查器控制。

```powershell
$music = '../simple-music'
$build = "$music/build-native-gui/release"
cmake -S $music -B $build -DBUILD_TESTING=ON "-DSIMPLE_MUSIC_STUDIO_DIR:PATH=$PWD"
cmake --build $build --target simple-music
$candidate = "$build/simple-music-Release.studio.json"
./build-s1/simple-studio.exe --project "$music/assets/native" --entry Settings.gui --candidate $candidate
```

- 用 **F11** 构建并启动。打开播放器设置，在检查器点“拾取”，再点播放器的输出设备选择框。检查器选中 `ComboBox Output`。在检查器按 **F4**，工作台选中 `Settings.gui` 中的 `ComboBox`。
- 回到工作台用 **Shift+F11** 结束候选，再按 **F2**。测试依次激活 `settings`、等待 `SettingsBody` 和 `Output` 可见，显示“回归通过 3 步”。
- 仅调试进程使用静音、独立测试资料和本地 GUI 源码。配置的资料目录会在同一构建配置的多次启动间保留。图片、字体、译文仍用应用资源。关闭联调时用 `cmake -S $music -B $build -USIMPLE_MUSIC_STUDIO_DIR` 重新配置，不再使用本机候选文件。

### 自动化复跑

先结束上述候选。使用有 pywin32 的 Python，在交互式 Windows 桌面执行。用例使用播放器默认 1280 × 840 dp 窗口和专用临时资料。先完成一次构建，让每轮只需增量构建。

```powershell
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_music_win32.py build-s1/simple-studio.exe $candidate build-s1/music-pick
```

[播放器联调用例](../tests/project_music_win32.py) 使用复制的候选和脚本，先按 PID 找到启动的目标，再向该窗口投递鼠标消息。对照用例把第 3 步换成对选择框执行不支持的 toggle。预期在分派前拒绝，显示步骤和原因，自动选中失败控件并定位声明。随后在编辑器产生未保存修改，再次定位要提示版本不一致。撤销后核对磁盘文件未变。

### 本轮记录

| 检查 | 结果 |
| --- | --- |
| 工作台与播放器构建 | 两套工具链均通过。生成候选中的应用与 NativeGui 文件摘要和磁盘一致。工作台未读取目标已加载模块清单 |
| 默认资源包 | 取消接入配置后构建通过，播放器原有 native_dsl 测试覆盖设置、参数变更及音效处理页面 |
| 手动路径与故障路径 | 两者均选中 Settings.gui 第 54 行第 25 列的 ComboBox，接收插槽的组件定义在 SettingsParts.gui 第 2 行 |
| 真实窗口采样 | 首次整窗只返回 59 个节点且标记截断。按原场景和节点重读子树，复核完整子树后才定位。F5 返回整窗采样 |
| 源码核对 | 入口与依赖摘要、类型、名称、范围和插槽祖先都参与核对。CTest 增加了错误入口、错误接收组件和缺失摘要的拒绝用例 |
| 桌面交互 | 检查过深浅主题检查器、拾取、F4、窗口切换和源码选择。首次查看发现状态行挤出了选中行，改为连接时预留位置，复验已能看到第 54 行及选区 |
| 回归 | Studio 两项 CTest、S1 至 S4 桌面脚本和播放器联调脚本通过。原生消息测试通过键盘删除产生确定的草稿，避免后台窗口未接收字符消息造成误判 |

S5.1 只验证 Windows 测试播放器。未操作真实账号、播放媒体或验证音频设备。联调使用显式本地源码，不能据此认定发行包能自动映射回源码。仅启动运行时检查器时，设置页索引仍有六处待核对项。S5.2 通过预览宿主注册来解决。

## S5.2 预览播放器的两个页面

沿用上面的构建目录和变量。在具备播放器运行环境的终端执行，两个入口各启动一次。预览用例另需 Pillow。启动工作台本身不会执行项目宿主。

```powershell
cmake --build $build --target simple-music music-studio-preview music-native-peer
$studio = './build-s1/simple-studio.exe'
$hostExe = "$build/music-studio-preview.exe"
$root = "$music/assets/native"
& $studio --project $root --entry Settings.gui --preview-host $hostExe --candidate $candidate
& $studio --project $root --entry Processing.gui --preview-host $hostExe
```

[预览回归](../tests/project_music_preview_win32.py) 从同一工作台执行下表操作。复跑时先关闭上述示例。宿主由播放器工具链单独编译，链接 [S2 预览库](../preview_host/CMakeLists.txt)，与播放器共用项目控件、主题、字体和音效的数值及预设绑定。工作台仍负责草稿快照、进程管理和诊断。

| 入口 | F7 中文深色 | F10 英文浅色 | 验收观察 |
| --- | --- | --- | --- |
| Settings.gui | 720 × 580 dp | 660 × 440 dp | 索引由 6 处待核对降为 0。选择 Studio B 并应用，切换中英文、交叉淡化开关。删除 import 后的空格，F7 重新挂载 |
| Processing.gui | 760 × 580 dp | 660 × 440 dp | 索引由 2 处待核对降为 0。低音增强把第一频段设为 5 dB，拖动时读数变为 −9.8 dB，松开后保持。把首个 Gap 从 12 改成 2，F7 后组间距收窄 |

两页关闭预览后均保留未保存提示，取消关闭工作台再撤销，磁盘内容逐字节不变。预览只显示可滚动正文，省略外部导航、对话框标题和页脚。字体使用应用的西文、中文回退与图标字体，译文来自现有资源包。使用虚拟输出设备，控制动作只改内存，切换入口或重启会重置样例。预览不创建播放器控制器，不连接设备、网络或账号，不验证系统快捷键和托盘。音效行宽取启动配置，大小对比使用 F7 和 F10。检查实际对话框和持久化分别使用下面两项。

## S5.3 真实布局与滚轮

使用打包 GUI 运行静音测试播放器。Windows 150% 缩放，分别在 960 × 680、1280 × 840 dp，下列路径覆盖中英文与深浅主题。设置、音效卡片在两种窗口均保持 720 × 600、760 × 600 dp，正文滚动容器分别为 718 × 428、758 × 428 dp。小窗主要减少外侧余量。小窗正文可见高度 384 dp，观察控件的 bounds 和 clip，正文外另有固定标题和按钮区。

测试只向本次进程的窗口投递鼠标移动和 WM_MOUSEWHEEL，按客户区换算屏幕位置。下表坐标为小窗 dp，正负位移指同一控件的纵坐标变化，负值表示内容向上。键盘只用于切换焦点和准备极值。

| 命中与前置条件 | 输入 | 实际结果 |
| --- | --- | --- |
| 未聚焦的 Output 中心 (436, 403) | −120 | 选择保持，父层内容 −32 dp |
| 设置正文左侧 (133, 352)，移到数值区，再到静音阈值中心 | −1200，再 −120 | 父层先移动 −320 dp，再移动 −32 dp。阈值保持 −60，未被悬停滚轮修改 |
| 31.5 Hz 滑块中心 (304, 336)，未聚焦 | −120 | 值保持 0，父层内容 −32 dp |
| 点击同一滑块后在当前中心操作 | −120、+120 | 0 → −0.1 → 0 dB，父层位移为 0 |
| 焦点保持在滑块，指针移到正文 (113, 352) | −120 | 值不变，父层内容 −32 dp |
| Home 到 −12、End 到 +12，在滑块继续向外滚动 | −120、+120 | 极值保持，父层分别移动 −32、+32 dp。焦点移至 63 Hz 后，原位置滚轮也交给父层 |
| 正文顶部向上、两页底部向下 | +120 或 −120 | 位置保持，在底部可完整操作关于按钮或限幅开关。再次打开设置回到顶部 |

未复现滚轮抢占、越界或小窗导致的固定区域遮挡。复现了预设更新使限幅按钮丢失语义名称，移除外层重复状态文字，并为开关提供动作标识。另在语言切换时发现说明仍使用旧译文，改用可见性绑定并同步更新离线提示。复跑核对了故障前后的名称、读数和实际字形。中途夹具误用了 Win32 Home/End 键码和英文完成按钮，已改为 SDK 键码及对应语言。

复验时补入了独立验收发现的边界。选中开关和语言按钮原先难以辨认焦点，改用对比色后确认焦点轮廓完整。均衡器原本把 −11.9 dB 的单位挤到第二行，调整后十个频段读数均为 52 dp 宽，实际裁切范围覆盖全宽。交叉淡化触发刷新时恢复原开关的焦点和滚动位置，关闭后再打开不再沿用上次刷新时的偏移。

## S5.4 隔离资料的业务回归

[播放器回归](../tests/project_music_win32.py) 保留 S5.1 的入口用例，另用 Footer.gui 和一份新建的临时资料，依次执行四次 F2。每次识别新的进程，检查 Volume 的 RangeValue，结束后通过只读查询独立核对 settings 中的 volume。

| 启动 | 读回与操作 | 结果 |
| --- | --- | --- |
| 1 | 默认 65，设置 37，断言 37 | 通过，持久化为 37 |
| 2 | 新进程读回 37，设置 37，故意断言 38 | 第 3 步失败，显示实际 37，自动选中 Volume 并定位 Footer.gui 第 345 行第 13 列的 MusicVolume |
| 3 | 只修正上一次的预期为 37 | 原用例通过 |
| 4 | 再次读回 37，恢复 65 | 断言与数据库均为 65，临时资料在测试结束时清理 |

### 复跑 S5

```powershell
$out = "$music/build-validation/s5"
python -B tests/project_music_preview_win32.py $studio $root $hostExe "$out/preview"
python -B "$music/tests/studio_layout_win32.py" "$build/simple-music.exe" --output "$out/layout"
python -B tests/project_music_win32.py $studio $candidate build-s1/music-volume
```

### 最终复验结果

Windows x64 Release 的 S1 至 S4 桌面脚本、两项 Studio CTest、两页预览回归、播放器联调与八组布局测试通过。播放器的七项资源、翻译、存储、选择、规则相关 CTest 通过。去掉接入选项后独立构建和 native_dsl 通过，随后恢复联调配置。独立 UI 验收复查两页各状态、滚动条拖动、开关中心与边缘命中、焦点、60 帧交互序列以及修订后的读数和语言切换，通过。详细分项结论见播放器仓库的 `docs/studio-integration.md`。

播放器测试需要已构建的 music-native-peer 和安装 SDK 配套的自动化客户端。桌面测试依次运行，截图、测量和日志由本机复跑生成。以上只覆盖 Windows x64 测试配置，未验证其他平台、安装版工作台、实际音频输出或线上服务。
