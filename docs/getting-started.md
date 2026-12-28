# 第一次使用 Simple Studio

已有 Windows ZIP 时，解压后可直接运行 `bin/simple-studio.exe` 打开检查器。要编辑自己的项目，在解压目录下执行以下命令，将 `GUI_ROOT` 指向项目目录，入口换成项目内的相对路径。

```powershell
./bin/simple-studio.exe --project "$env:GUI_ROOT" --entry Main.gui
```

下面的练习使用 Studio 仓库中的示例。ZIP 不包含示例项目、自定义预览宿主或测试目标。请在仓库根目录按 [源码构建说明](../README.md#从源码构建) 或 [独立 SDK 说明](s12-install.md) 准备环境。以下使用 Windows、Ninja 和 Release 配置。每次练习结束后关闭工作台，再从开发终端启动下一个示例。

## 1. 构建工作台和两个示例

```powershell
# 已按独立 SDK 说明配置时，跳过下面的配置命令。
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --target simple-studio studio-level-preview studio-source-target
```

如果项目已有其他构建目录，用实际目录替换下文的 `build`。多个配置共存时确保程序和候选文件来自同一配置。

## 2. 试用编辑器和设计画布

```powershell
./build/simple-studio.exe --project examples/editing --entry Main.gui
```

把光标放到 `FontSize` 中，按 **Ctrl+J** 查看补全，按 **Esc** 关闭。将数字 `20` 改为 `"large"`，按 **F8** 定位类型错误，再撤销修改。按 **Shift+F9** 打开画布，点击 Continue，核对控件树、源码与属性是否同时选中 Action。详见[编辑与诊断](s7-editing.md)和[画布与组件设计](m2-design.md)。

## 3. 打开项目并预览草稿

```powershell
./build/simple-studio.exe --project examples/preview-project --entry Main.gui --preview-host ./build/studio-level-preview.exe
```

在左侧活动栏点「项目」「大纲」「属性」可以收起或重新打开对应面板。拖动页签改变停靠位置，拖动分隔线调整宽度。**Ctrl+B** 切换项目文件，**F8** 逐项定位问题。标题栏右侧是预览与运行命令，文件路径旁是导航和编辑命令。详见[项目工作台界面](workbench.md)。

1. 选中源码中的控件或属性，按 **F9** 查看对应的属性与引用。按 **F6** 切换焦点。
2. 修改一个现有的数字属性。按 **F7** 在中央运行包含草稿的页面，用“选择元素”拾取并修改属性。按 **Shift+F7** 回到编辑画布，结构修改在编辑模式完成。宿主退出后，工作台的未保存内容仍然存在。
3. 按 **Ctrl+Z** 撤销试验，按 **Shift+F7** 停止预览。需要保留修改时用 **Ctrl+S** 保存当前文档。只想试用时退出并放弃示例改动。

跨文件导航可用 `examples/project` 的 `Main.gui`。选中第二个 `Heading`，按 **F12** 查定义、**Alt+B** 返回。更多操作见 [项目工作台](s1-project.md) 和 [属性与资源](s3-properties.md)。

## 4. 切换语言并核对译文

```powershell
$demo = Join-Path build ("properties-" + [guid]::NewGuid())
Copy-Item -Path examples/properties -Destination $demo -Recurse
./build/simple-studio.exe --project $demo --entry Main.gui
```

按 **Ctrl+F10** 编译，等到提示成功后按 **F7** 查看中文“监听”，再按 **F10** 查看英文“Monitor”。**Ctrl+R** 可搜索译文并定位引用。详见[资源与译文](s9-resources.md)。

## 5. 创建视觉基线并启动候选工作台

示例候选的语义用例操作 `Mixer.gui`，视觉计划另用 `examples/quality.gui`。首次比较前，在仓库根目录执行以下命令。输出目录必须尚不存在，已有基线时直接复用。

```powershell
./build/simple-studio.exe --preview examples/quality.json --snapshot build/quality-baseline --snapshot-only
```

构建使用磁盘内容，运行前请保存要测试的草稿。用下面的命令打开项目。保留这个工作台窗口，继续完成第 6 步。

```powershell
./build/simple-studio.exe --project examples/run-project --entry Main.gui --candidate ./build/studio-source-target-Release.studio.json
```

## 6. 调试、运行语义用例并比较截图

1. 按 **F11**。看到目标 PID 和版本摘要后，在检查器里展开控件树，选择 `Gain`，按 **F4** 回到工作台中的声明。
2. 在工作台按 **Shift+F11** 结束候选，按 **F2** 执行回归。预期看到“回归通过 5 步”。[失败定位示例](s4-run.md) 说明怎样通过修改测试预期复现一次失败。
3. 按 **Shift+F11** 结束本次候选，保留工作台供下一步操作。只关闭检查器会保留候选进程。
4. 按 **Ctrl+F2** 查看语义结果，按 **Shift+F2** 比较八组截图。保持页面、计划、字体和显示环境不变时，预期八组一致。用「上组」「下组」查看各组证据。详见[测试管理](s10-results.md)。

## 遇到问题

| 现象 | 优先检查 |
| --- | --- |
| 找不到示例程序或候选文件 | 检查 BUILD_TESTING、目标和生成配置，确认命令中的文件名与构建目录一致 |
| 预览提示未知类型 | 确认指定的宿主注册了当前项目控件，示例中的电平控件需要 studio-level-preview |
| 提示端点已占用 | 检查是否有同应用的其他测试进程。先结束自己启动的上一轮候选 |
| 运行时与源码不一致 | 确认项目根和入口，比较磁盘版本与草稿。保留所需编辑后重新构建并连接 |
| 检查树只显示一部分 | 在授权的目标中用拾取定位，再从完整子树核对。检查器只读快照会受采样预算限制 |

下一步按 [应用接入指南](project-integration.md) 为自己的项目选择合适入口。
