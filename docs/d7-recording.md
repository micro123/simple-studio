# D7 录制可独立复跑的语义测试

D7.1 使用 libsimple `fee547bb` 源码联编，目标为同次构建的 `studio-record-target`。当前在 Linux X11、Xvfb、软件后端验证。复跑只依赖目标、Python 客户端和命令行 DevTools，Studio 可以退出。

## 录制

在 Studio 仓库根目录执行。示例由测试构建生成，要求目标显式开启 `allow_actions`。已有的 Python 文件不会被覆盖。

```sh
mkdir -p build/d7
./build/studio-record-target &
target=$!
./build/simple-studio -a studio.record.fixture --record build/d7/settings.py
```

从左侧选择唯一的控件标识，右侧按执行顺序列出已确认的步骤。鼠标点击控件行或用 **Alt+上 / 下** 改变选择。**F5** 重新读取状态。以下步骤中的按键都在 Studio 窗口使用。

| 步骤 | 选择 | 操作 | 目标或脚本中的结果 |
| --- | --- | --- | --- |
| 1 | Settings | F6 激活 | 目标显示 Repeat、Done 和 Gain |
| 2 | Repeat | F7 等待可见 | 复跑时等到该控件可见 |
| 3 | Repeat | F6 切换 | 目标开关从关变为开 |
| 4 | Done | F6 激活 | 关闭设置 |
| 5 | Settings | F6 激活 | 重新打开设置 |
| 6 | Repeat | F8 断言开关 | 将此刻观察到的 `checked` 写入预期 |
| 7 | Gain | Alt+V、Ctrl+A、输入 43，按 F6 | 写入请求值 43，步长 5 的目标接纳 45 |
| 8 | Gain | F8 断言数值 | 重新读取目标，写入实际值 45 |

读取范围值须授予 `allow_read_content`，修改须另授予 `allow_edit`。无法读取时不显示编辑器。越界值在发送前被拒绝，控件只读时禁用编辑。端点拒绝编辑时停止录制，不追加失败步骤。录制和复跑均区分请求值与目标接纳值。

按 **Ctrl+S** 导出，**Ctrl+Q** 退出。动作会立刻在真实目标上执行。关闭录制器不会撤销业务动作，未导出的步骤也不会自动落盘。等待与断言由用户显式添加。导出后可在脚本顶部编辑 `STEPS`，每一项依次为操作、标识、预期。

## 在新进程复跑

```sh
kill "$target"
wait "$target" || true
./build/studio-record-target &
target=$!
export PYTHONPATH="../libsimple/tools/automation"
export STUDIO_DEVTOOLS="build/_deps/libsimple/tools/simple-native-devtools/simple-native-devtools"
python3 -B build/d7/settings.py --devtools "$STUDIO_DEVTOOLS"
kill "$target"
```

看到新目标输出 `ready` 后再运行测试。脚本每一步重新查找标识，默认等待上限 3 秒，可用 `--timeout` 调整。等待只读取快照。动作要求可见、可用且支持对应模式，发出一次后核对回执中的窗口、场景、节点和序号。断言需要实际观察到预期状态。复跑成功输出 `passed 8 steps`，失败返回非零并指出步骤和目标。换用其他项目时应由测试环境准备好初始状态和目标进程。

## 验收与边界

```sh
ctest --test-dir build -R '^studio_record_navigation$' --output-on-failure
# 沿用上面的 PYTHONPATH 和 STUDIO_DEVTOOLS
python3 -B tests/record_navigation.py build/simple-studio build/studio-record-target build/d7/matrix --matrix
```

本次源码联编通过 Studio 全部 9 项 CTest 和 libsimple 的 3 项自动化相关 CTest。录制与回放测试另连续通过 3 次。D7.1 增加了数值断言画面，四组界面检查各输出 6 张截图。GCC 和 Clang 均通过新增公开头文件的语法检查。

- 新目标按顺序报告打开、一次切换、关闭、重新打开，第二次打开时开关为开。将预期改成 `unchecked` 后在第 6 步超时退出，开关仍只切换一次。
- 两个 Settings 在第 1 步触发歧义，未进入业务回调。未授权目标拒绝操作。主动终止目标后刷新会停止录制。另一个目标在打开设置后、发回回执前退出，录制器不追加该动作，复跑停在第 1 步，不进入第 2 步。
- 核对后清理本轮生成的矩阵目录。若要保留导出的回归脚本，请单独保存，避免删除整个 `build/d7/`。
- 矩阵额外使用 ImageMagick、xrdb、xrandr。检查启动、六步列表、数值断言、最小窗口、导出完成和回执丢失六个画面，覆盖浅深主题及 96、192 DPI。最小窗口曾裁到脚本路径，已缩短步骤行高。选中行使用色块和独立标记，与悬停区分。
- 快照返回后执行器可能仍占用单请求名额。联调中遇到过一次动作请求超限。共用通道在发送紧邻的 `perform` 前留出 2 ms 间隔。该间隔不能保证端点可用，超限、通信失败和回执异常仍按失败停止。
- 支持在 Studio 内主动执行的 Invoke、Toggle 和 SetRangeValue，适用于单窗口、稳定且唯一的 AutomationId 或声明名。录制样本上限 1024 个节点，截断时停止。不会捕获目标窗口内的任意点击、按键或文字。语义动作无法证明鼠标命中、遮挡或滚轮交接，原生输入诊断仍使用 [D3](d3-input-tracing.md)。
