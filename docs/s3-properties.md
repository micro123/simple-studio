# S3 属性、模型和资源

本轮基线为 Studio `f9156e8` 上的 S3 增量和 libsimple `113b7bc0`。Windows x64、MSVC Release、软件呈现、150% 缩放。框架的单选列表焦点绘制与同期的滚动条改动分别提交。

## 从控件走到配置

在源码中点到控件名、属性名或具体表达式，也可以先从检查器按 F4 定位。按 **F9** 打开属性栏。选中控件名时显示该控件的第一项直接属性，选中属性名时定位值，选中模型、资源或翻译调用时定位对应条目。当前控件没有直接属性时不向其他控件写值。再次按 F9 收起属性面板。项目文件和大纲可以同时保留。

**F6** 依次聚焦属性、输入、引用和源码。方向键选择，Enter 将当前内容选中供输入或复制。下方列出引用行号、相对文件名和控件类型。选择另一处引用可打开关联文档，Alt+B 恢复原选区与视口。单选列表中，键盘与自动化的焦点框跟随可见选中项。鼠标接管后保留底色。没有可见选中行时焦点框留在列表外缘。

| 选择对象 | 匹配与操作 |
| --- | --- |
| 控件标题 | 显示名称与类型，未命名时显示类型。选中后定位到声明，查看直接属性数量和同类型控件，标题只读。 |
| 控件属性 | 按当前声明类型与属性名列出同类声明。输入完整单行表达式，点「应用到草稿」。使用控件目录和 `UiSourceBuffer::set_literal` 或 `set_expression`，静态校验与版本检查失败时零写入。撤销和 Ctrl+S 沿用当前文档。动态节点、重复声明、未注册及多行属性在面板只读。 |
| 模型 | 对 `model.name` 等直接绑定和消息内的模型路径按原路径定位。对应 `sample` 里的已有标量可以保存。业务模型、组件输入和局部变量不推导为 C++ 定义。修改绑定本身需选上一级属性。 |
| 资源 | 按正式词法序列识别 `resource("key")`，解码字符串键，跳过注释和字符串内的伪调用。对应预览配置中的 `resources`，例如同一主题色 `accent` 在两个文件中各引用一次。 |
| 翻译 | 使用 Core 的 `scan_source_calls` 提取 `tr` 和 `trn`，保留单复数原文。入口统一设置消息域和消歧上下文。校验基础清单中的 ID 和签名，显示文件行号、可复制 ID 及已加载目录的译文形式。译文的维护、复核和编译仍使用既有翻译工作台及 `simple-i18n`。 |

范围为当前入口及已加载依赖的直接属性，包含草稿。导入变化、依赖缺失或语法错误会标明部分结果。事件、独立样式、运行时注入以及宿主程序提供的动态引用不在计数内。表达式最终能否挂载由项目预览宿主检查。

**保存配置会直接写磁盘。** 输入一个 JSON 标量，字符串包含双引号。面板用 nlohmann_json 3.12 的位置记录定位值，复核原始字节，复用 `parse_preview_settings` 检查资源和样例。用 `SourceFile` 核对文件基线并发布单一替换，保留其他字节和格式。外部修改时拒绝覆盖，重新选择字段再读。无条件替换平台仍有最后一次观测至发布之间的竞态。配置写入不进入 .gui 撤销历史。输入框内未应用的内容在切换字段时丢弃。

## 两组预览

从 Studio 根目录用 PowerShell 7 运行，先按 README 构建。将 `simple-i18n` 加入 PATH。以下命令在构建目录准备独立副本，复跑会重置副本中的样例修改。

```powershell
$demo = "build-s1/s3-example"
New-Item -ItemType Directory -Force -Path $demo | Out-Null
Copy-Item -Path examples/properties/* -Destination $demo -Recurse -Force
simple-i18n compile --strict --project "$demo/translations/i18n.project.json" --out "$demo/output"
if ($LASTEXITCODE) { throw "翻译编译失败" }
$config = Get-Content -Raw -LiteralPath "$demo/Main.preview.json" | ConvertFrom-Json
$config | Add-Member -NotePropertyName catalog -NotePropertyValue "output/catalogs/studio.monitor/zh-CN.json"
$config | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath "$demo/Main.preview.json" -Encoding utf8
./build-s1/simple-studio.exe --project $demo --entry Main.gui
```

1. 在 Main.gui 的 `model.name` 上按 F9，确认样例值为 `"Studio A"`。选择 `Section / FontSize`，修改数值并撤销。查看翻译 `Monitor` 的中文「监听」。
2. 选择资源 `accent`，跳到 Detail.gui 再返回。选择资源 `paper`，输入 `"#e4efff"` 并点「保存配置」。
3. **F7** 查看 A 组中文 520 × 300 dp，**F10** 切换到 B 组英文 360 × 288 dp。两组应有相同的浅蓝背景与数值 67。按 Shift+F7 停止。

两个快捷键依次重启同一套 S2 宿主，重新读取配置和当前草稿。B 组在 A 组基础上用 `alternate` 覆盖 `width`、`height`、`font_size`、`language`、`dark` 中的一项或多项。缺少 B 组时给出提示。资源和模型由两组共享。自定义宿主要同步重建。

入口配置的 `definitions` 指向项目内基础清单，`catalog` 可指定一份由工具编译的语言目录文件，`context` 是可选的原文上下文。路径均相对项目根。示例源码直接打开时使用基础原文。目录未包含译文时使用框架回退规则。配置限 128 KiB，面板定位所读单个翻译文件限 1 MiB。提取更新请用 `simple-i18n scan --sources examples/properties/sources.json --project examples/properties/translations/i18n.project.json --out build-s1/updated`，复核后再编译。

## Windows 复验

桌面回归需要 pywin32，属性行文字居中检查还需要 Pillow。当前工作台的分层显示和验收记录见[项目工作台界面](workbench.md)。

```powershell
cmake --build build-s1 --target simple-studio studio-level-preview studio-source-target studio-project-tests studio-layout-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_navigation_win32.py build-s1/simple-studio.exe
python -B tests/project_preview_win32.py build-s1/simple-studio.exe ../libsimple/tests/fixtures/fonts/LatoLatin-Regular.ttf
python -B tests/project_properties_win32.py build-s1/simple-studio.exe simple-i18n
```

- 两项 CTest 通过。索引测试含属性命令、过期版本、注释、转义键、复数消息、草稿引用与翻译身份。S1 至 S3 的桌面脚本均通过。S3 在临时项目严格编译译文，验证跨文件返回、无效 JSON 拒绝、转义字符串单值写入、配置外部修改冲突和两次独立预览。两次从客户区内边距读取的颜色均为 `#e4efff`。非法清单路径和重复配置键均拒绝。
- 实际查看 1080 × 740 和 920 × 560 dp 窗口、深浅主题、单选行键盘与鼠标切换、列表滚动、焦点移动、输入选择、禁用状态、提示行和预览画面。修正了列表整框、窄栏长路径和选中项定位。面板显示字段名或译文，完整位置可在状态栏查看。未增加图标或遮罩。框架列表测试 18 项和焦点相关测试 6 项通过。
- 范围仅为本机 Windows 源码联编与示例。未对其他平台、安装包、独立 SDK 或播放器实际业务代码验收。
