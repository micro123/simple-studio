# 第一次使用 Simple Studio

[资源与译文](s9-resources.md)支持 Ctrl+R 反查和 Ctrl+F10 编译。

点击「设计」或按 Shift+F9 打开[设计画布](s8-design.md)，用工具箱向静态容器添加子控件。

[源码补全与类型化属性](s7-editing.md)使用 `examples/editing`。在属性名处按 Ctrl+J，按 F8 定位错误，按 F9 查看具体类型。

先在示例里完成一次修改，再试运行时定位。以下命令从 Studio 仓库根目录运行，使用 Windows、Ninja、Release 和启用测试的构建目录。先按 [README](../README.md#从源码构建) 准备框架源码和构建环境。所有命令都在同一个开发终端中运行。

## 1. 构建工作台和两个示例

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --target simple-studio studio-level-preview studio-source-target
```

如果项目已有其他构建目录，用实际目录替换下文的 `build`。多个配置共存时确保程序和候选文件来自同一配置。

## 2. 打开项目并预览草稿

```powershell
./build/simple-studio.exe --project examples/preview-project --entry Main.gui --preview-host ./build/studio-level-preview.exe
```

在左侧活动栏点「项目」「大纲」「属性」可以收起或重新打开对应面板。拖动页签改变停靠位置，拖动分隔线调整宽度。**Ctrl+B** 切换项目文件，**F8** 逐项定位待核对引用。标题栏右侧是预览与运行命令，文件路径旁是导航和编辑命令。详见[项目工作台界面](workbench.md)。

1. 选中源码中的控件或属性，按 **F9** 查看对应的属性与引用。按 **F6** 切换焦点。
2. 修改一个现有的数字属性。按 **F7** 查看包含草稿的独立预览。再改一次，按 **F7** 重启预览。预览窗口关闭后，工作台的未保存内容仍然存在。
3. 按 **Ctrl+Z** 撤销试验，按 **Shift+F7** 停止预览。需要保留修改时用 **Ctrl+S** 保存当前文档。只想试用时退出并放弃示例改动。

跨文件导航可用 `examples/project` 的 `Main.gui`。选中第二个 `Heading`，按 **F12** 查定义、**Alt+B** 返回。更多操作见 [项目工作台](s1-project.md) 和 [属性与资源](s3-properties.md)。

## 3. 构建、调试并跑一条测试

```powershell
./build/simple-studio.exe --project examples/run-project --entry Main.gui --candidate ./build/studio-source-target-Release.studio.json
```

1. 按 **F11**。看到目标 PID 和版本摘要后，在检查器里展开控件树，选择 `Gain`，按 **F4** 回到工作台中的声明。
2. 在工作台按 **Shift+F11** 结束候选，按 **F2** 执行回归。预期看到“回归通过 5 步”。[失败定位示例](s4-run.md) 说明怎样通过修改测试预期复现一次失败。
3. 结束本次候选再退出。构建使用磁盘内容，运行前请保存要测试的草稿。只关闭检查器会保留候选进程。

## 遇到问题

| 现象 | 优先检查 |
| --- | --- |
| 找不到示例程序或候选文件 | 检查 BUILD_TESTING、目标和生成配置，确认命令中的文件名与构建目录一致 |
| 预览提示未知类型 | 确认指定的宿主注册了当前项目控件，示例中的电平控件需要 studio-level-preview |
| 提示端点已占用 | 检查是否有同应用的其他测试进程。先结束自己启动的上一轮候选 |
| 运行时与源码不一致 | 确认项目根和入口，比较磁盘版本与草稿。保留所需编辑后重新构建并连接 |
| 检查树只显示一部分 | 在授权的目标中用拾取定位，再从完整子树核对。检查器只读快照会受采样预算限制 |

下一步按 [应用接入指南](project-integration.md) 为自己的项目选择合适入口。

## 对照回归结果

使用带候选的工作台，按 Ctrl+F2 查看测试结果，F2 执行语义测试，Shift+F2 比较已建立的视觉基线。基线生成和判定方法见 [S10 测试管理](s10-results.md)。
