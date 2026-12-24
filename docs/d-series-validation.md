# D 系列深化验收

2026-12-24，在 Studio `3ba9ef9` 与 libsimple `fee547bb` 上源码联编。使用 Linux X11、Xvfb、软件渲染及真实目标进程。Studio 9 项 CTest 和框架的 5 项相关 CTest 全部通过。GCC 与 Clang 均通过涉及的公开头语法检查。未验证安装版、独立 SDK、原生 Wayland 和其他平台。

## 验收结果

| 操作 | 预期与实测 | 失败或缺口处理 |
| --- | --- | --- |
| D2.1 选中自绘标题，F8 后改变窗口大小 | 同一成功帧内第一段 172 / 210 dp，第二段 282 / 90 dp。报告第二段超宽 192 dp | 未传输测试正文。框架另绘制 33 段，保留前 32 段并标明截断 |
| D3.1 选中 Save，开启输入追踪，在第二层浮层点击并停止后重试 | 窗口点 (39,145) 对应局部点 (15,25)，布局左边界为 24 dp，变换后的绘制左边界为 116 dp。两次均交给内层按钮 | 另用滚轮核对 Slider 和 Scroll 的裁剪路径、消费交接和记录丢失 |
| D4.1 F7 触发一次慢帧 | 两个来源，说明控件重绘两次，Pulse 请求一次布局，合并两次，实际布局一次 | 空闲、历史覆盖、关闭采集后重绘分别验证。主机阶段计时不等同于 GPU 计时 |
| D5.1 固定计划和字体，跨进程复跑 | 原页八组像素差异均为零。标题字号从 22 改到 18 后八组均有差异图，声明为第 4 行，结构不变 | 就绪节点缺失或字体配置不同列为复核，已有输出目录拒绝覆盖 |
| D6.1 选择 Card，再选择 Action 按 F4 | 二者均定位实例 Main.gui 第 1 行第 37 列，定义 Part.gui 第 1 行第 11 列 | 分别改入口和依赖后提示过期，保存快捷键没有改动文件。框架另验证递归依赖的路径拒绝 |
| D7.1 设置 Gain 为 43，再断言 45 | 步长 5，导出八步脚本并在新目标上复跑成功 | 越界值未发出，未授权或只读在第 7 步停止，错误预期在第 8 步失败。丢失回执不重试 |

## 复跑

先按 README 构建。以下命令分别在两个仓库执行，框架使用已启用 NativeGui 和测试的构建目录。

```sh
# simple-studio
ctest --test-dir build --output-on-failure
# libsimple
ctest --test-dir build-retire/full -R '^native_gui_(source|diagnostics|automation(_endpoint|_client)?)$' --output-on-failure
```

Studio 内的 X11 测试共用 CTest 资源锁，避免多个 xvfb-run 同时选到同一显示。独立截图检查需 ImageMagick、xrdb、xrandr。以下命令在 Studio 仓库执行。每轮新建临时目录，终端会显示路径。交互运行时，在另一个窗口查看截图，按回车结束。命令结束或失败退出时清理本轮矩阵输出。CTest 单独生成的布局采样见 [验证产物](../README.md#验证产物)。

```sh
(
    set -e
    out=$(mktemp -d build/dseries.XXXXXX)
    trap 'rm -rf -- "$out"' EXIT
    export PYTHONPATH=../libsimple/tools/automation
    export STUDIO_DEVTOOLS=build/_deps/libsimple/tools/simple-native-devtools/simple-native-devtools
    for phase in layout input frame source record preview; do
        fixture=build/studio-$phase-target
        if [ "$phase" = preview ]; then fixture=examples/quality.json; fi
        python3 -B tests/${phase}_navigation.py build/simple-studio "$fixture" "$out/$phase" --matrix
    done
    if [ -t 0 ]; then
        printf '请检查 %s 中的截图，按回车清理并退出。' "$out"
        read -r answer
    fi
)
```

六组界面流程各覆盖浅色、深色及 96、192 DPI。抽查了多段布局、嵌套浮层、慢帧、快照差异、导入组件和数值录制画面。检查键盘和鼠标选中、滚动、输入焦点与最小窗口。将过长的组件类型前缀从标题中去掉，并把命中位置超出绘制区域的提示放到独立一行。录制面板保留请求值和实际值两行，关闭和拒绝路径不生成额外步骤。
