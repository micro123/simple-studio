# Simple Studio

用于检查 NativeGui 应用的独立桌面工具。R0 可以连接本机已发布的自动化端点，选择窗口、展开控件树，查看节点名称、类型、编号、父节点及采样信息。框架已提供只读布局数据，Studio 的布局详情界面将在 L2 实现。

## 从源码构建

开发期间使用本地 `libsimple` 源码。默认将两个仓库放在同一目录下，框架需包含 `libsimple/native_gui/inspection_client.hpp` 及对应实现。CMake 会在 Studio 的构建目录内编译框架，无需预先安装 SDK。

以下命令从本仓库根目录执行。准备 CMake 3.24 以上、Ninja、支持 C++23 的编译器、libclang 和框架的 NativeGui 构建依赖。Linux X11 联调测试还需 Python 3、Xvfb、xvfb-run、xauth 和 xdotool。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
```

若框架检出在其他位置，在配置命令中加上 `-DSTUDIO_LIBSIMPLE_SOURCE_DIR=/path/to/libsimple`。仅构建应用时可加 `-DBUILD_TESTING=OFF`，此时不会生成示例目标。

## 连接第一个应用

在同一用户的桌面会话中打开两个终端，分别执行以下两条命令。等目标输出 `ready` 后启动 Studio。

```sh
./build/studio-target
./build/simple-studio --application studio.fixture
```

第一扇窗口包含四个节点。展开 Settings，选择 Reset，右侧显示它的类型、编号和父节点。切到第二扇窗口后应只显示 About。按 **F5** 刷新，按 **Ctrl+Q** 退出 Studio，目标进程可以继续运行。

直接运行 `./build/simple-studio` 可从界面填写应用 ID 和端点名。默认端点名为 `native-gui`，也可用 `--endpoint` 指定。应用必须主动开启自动化端点。连接失败时先核对目标进程、应用 ID、端点名及运行时目录。使用 `--verbose` 可记录状态和选中的节点编号。

Studio 按需采样。目标退出后，下次读取时会清空旧树并报告断开。目标重启后可重新连接。若采样达到端点预算，节点数只代表收到的部分，不能据此判断目标缺少某个控件。

## 复现布局样例

Linux X11 测试构建还会生成 `studio-layout-target`。在两个终端分别运行以下命令，目标进程会把诊断样本写到标准输出。

```sh
./build/studio-layout-target > build/layout.jsonl
./build/simple-studio -a studio.layout
```

把目标窗口缩到 480 dp 宽，观察 A3 按钮右侧，再在目标窗口按 **F6** 横向滚动。对比 A4 的长文字。Studio 目前只显示树与节点身份，几何和声明的逐项对照见 [L1 数据联调](docs/l1-validation.md)。

## 开发记录

- [R0 联调记录与复现步骤](docs/r0-validation.md)
- [L0 布局样例与载荷基线](docs/l0-baseline.md)
- [L1 只读布局数据联调](docs/l1-validation.md)
- [产品路线图](docs/simple-studio-roadmap.md)
- [布局检查器分阶段计划](docs/native-gui-layout-inspector-plan.md)
