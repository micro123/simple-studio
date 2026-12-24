# D6 从运行中的控件定位并修改 Width

## 在独立样例中复现

以下命令在 Studio 仓库根目录运行。示例只写入新建的临时目录。目标进程和 Studio 需要在同一用户会话中运行。

```sh
project=$(mktemp -d)
cat > "${project:?}/Main.gui" <<'GUI'
component Main {
    Button Action { Width: 144; Height: 44; Text: "Apply"; }
}
GUI
./build/studio-source-target "$project/Main.gui" &
./build/simple-studio --project "$project" -a studio.source.fixture
```

1. 在控件树选中 **Button Action**，按 **F4**。右侧显示项目相对路径、行列、组件、实例和已核对的宽度。
2. 输入 `216`，按 **Ctrl+Enter**。检查差异 `144 → 216 dp`。此时磁盘和运行中的页面都未改变。按 **Alt+Z** 可以撤销草稿。
3. 点击 **确认保存** 或按 **Ctrl+S**。Studio 重新读取目标窗口，核对通过后发布。当前页面继续显示旧值。保持原实例时，按 **Alt+Z** 可以预览反向修改，再按 **Ctrl+S** 确认恢复。
4. 保存 216 后，重启目标或在样例目标窗口按 **F5** 重新挂载页面。回到 Studio 刷新或重新连接，再选中 Action 按 **F4**，核对新实例的宽度为 216。

草稿和本次撤销历史只属于当前选中项。切换节点、刷新、断开或关闭时会丢弃，均不会触发保存。已经保存的文件不受影响。没有指定 `--project` 时只保留原有检查功能。`--preview` 使用单独的预览窗口，不能和项目模式同时使用。

## D6.1 从实例核对定义

在同一项目中创建 `Main.gui`，内容为 `import "Part.gui"; component Main { Part Card {} }`。再创建 `Part.gui`，内容为 `component Part { Button Action { Width: 144; Text: "Apply"; } }`。用上面的目标命令打开入口。选择 Card 或其子节点 Action 后按 F4，实例在 Main.gui，定义在 Part.gui。Studio 先核对项目边界，再按导入图摘要、声明范围、类型和实例定位。修改任一文件后重新按 F4，显示已过期且保持只读。刷新目标挂载和 Studio 快照后才能核对新版本。

两组样例核对完毕后，关闭 Studio 和目标进程。在原终端核对 `$project` 指向本轮临时目录后，删除其中的样例文件 `Main.gui` 和 `Part.gui`，再用 `rmdir -- "${project:?}"` 移除空目录。

## 写入条件

- 目标通过 `UiDocument::load` 从本地绝对路径加载单文件页面，用 `freeze_imports()` 固定依赖。页面必须位于显式指定的项目目录内。路径经过符号链接、文件缺失、内存源码、导入图或旧端点缺少摘要时，编辑入口拒绝写入。
- 定位和确认保存都会通过原连接重新读取完整窗口。核对窗口、场景、节点、父节点、页面实例、解析身份、依赖代次、组件、声明范围和宽度。窗口被截断、实例重新挂载或同一声明在该窗口存在多个实例时停止。其他窗口和其他进程中的实例不在核对范围内。
- 将磁盘原文摘要与目标记录的摘要比较，再按原始字节范围、组件、类型和名称定位节点。只接受唯一静态、非负且有限的 Width 数值，运行时声明也须相同。动态节点、复用组件、绑定、重复属性和继承值都保持只读。
- `UiSourceBuffer::set_literal` 生成草稿，Studio 核实变动仅限该值。`NativeDesigner::SourceFile::save_current` 复用 Designer 的文件观察与原子发布流程，发现外部修改时拒绝覆盖。当前平台不支持按观察值原子替换，最后一次检查和发布之间仍有并发写入的时间窗口。目标检查与磁盘写入也不构成跨进程事务。发布后若持久化确认失败，应先重新打开文件核对。

## 自动化检查

```sh
ctest --test-dir build -R '^studio_source_navigation$' --output-on-failure
python3 -B tests/source_navigation.py build/simple-studio build/studio-source-target build/d6/matrix --matrix
```

第一条启动真实的目标和 Studio 进程，验证预览、两种撤销、确认保存、重启后重新定位，以及外部改动、实例变化、越界路径、重复实例和绑定的拒写。文件检查逐字节比较中文注释和 CRLF，外部改动用同长度内容并恢复原修改时间。第二条另需 ImageMagick、xrdb 和 xrandr，在深浅主题及 96、192 DPI 下保存截图，并检查鼠标悬停在标签或箭头、按下标签时整行选中背景是否一致。
