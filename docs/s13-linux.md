# S13 Linux 工作台与工程稳定性

2026-12-25，Studio `452eeaf` 加本轮修改，libsimple `3b423e42`。环境为 Arch Linux x86_64、GCC 16.2.1、Ninja、Release、X11／Xvfb。目标是同仓库的 `studio-source-target`，候选版本 0.1.0。本轮排除 Windows，未验证原生 Wayland、物理显示器、其他输入法或发行版。未改动或运行用户的播放器项目。

## 验收结果

| 路径 | 结果 |
| --- | --- |
| 本地源码联编 | CTest 11/11 通过。覆盖项目索引、布局数值、工作台、连接会话、录制、源码、预览、帧、输入、布局导航及布局基线 |
| 独立安装的 libsimple SDK | 清空 `STUDIO_LIBSIMPLE_SOURCE_DIR` 后由 `find_package` 配置。项目索引、布局数值和工作台 3/3 通过。其他 8 项依赖源码构建的目标或工具 |
| 源码联编后安装 | 从空目录启动，96 DPI 深色，六组工作台用例通过 |
| 独立 SDK 构建后安装 | 从空目录启动，192 DPI 浅色，六组工作台用例通过。项目、安装前缀均包含中文与空格 |

[工作台回归](../tests/project_x11.py)通过 X11 窗口发送实际按键和鼠标事件，读取提交帧日志、项目文件和子进程状态。两种安装版均取消 `LD_LIBRARY_PATH` 和翻译工具覆盖，检查主程序、预览宿主、翻译工具的 `ldd` 结果与安装库目录，逐字节核对界面声明、图标和字体。运行结束时启动目录仍为空。F11 和 F2 使用构建目录中的示例目标及候选配置，开发工具链与目标 SDK 仍需可用。安装目录不包含编译器及任意外部应用的依赖。

| 用例 | 实际核对 |
| --- | --- |
| `editing` | F8 定位非法字号，F9 修改属性并保存，逐字节对照原文。进入设计模式，插入按钮并撤销 |
| `recovery` | 跨文件 F12 后正常重开，核对活动文件、选区和布局。粘贴中文，等备份写入后强制终止并重开。杀掉预览宿主并重新预览。外部改写后保存被拒，重开保留冲突备份。还原磁盘基线后恢复、保存，另一次修改确认放弃后立即清理备份 |
| `resources` | Ctrl+F10 编译译文，F7 和 F10 分别启动中文与英文预览 |
| `run` | F11 构建、启动并连接调试。F2 故意使用错误的期望值，定位到 `Mixer.gui:5:9`，修正后同一用例通过 5 步 |
| `visual` | 在临时目录建立八组快照，拒绝再次写入同一目录。改变字号后 Shift+F2 报八组差异，复原后八组一致。前后核对全部 PNG 和报告内容不变 |
| `large` | 生成固定项目，分别启动两个新进程，记录下表指标 |

工作区恢复仅在显式指定 `--workspace` 时启用，见[草稿恢复与冲突处理](workbench.md#草稿恢复)。强制终止覆盖已成功备份的草稿，不能保证恢复最后一次备份后的输入。未模拟断电、存储设备故障或多个进程共用同一个工作区。

## 大项目基线

入口导入 64 份组件文件，每份包含 64 个 TextBlock，共 65 个文件、4,096 个文本控件声明。测量的是索引和工作台切换文档，未把全部控件实例化在同一个窗口。

| 联编版，96 DPI 深色 | 启动至首帧观测 | 初次索引 | 选中后 RSS | 选中文件至帧观测 |
| --- | ---: | ---: | ---: | ---: |
| 第一次打开 | 830.7 ms | 626.6 ms | 131,028 KiB | 29.2 ms |
| 第二次打开 | 779.9 ms | 584.1 ms | 131,512 KiB | 29.4 ms |

启动时间含索引。索引用工作台 `--verbose` 输出的 `index_us`，内存取自进程的 `/proc/<pid>/status`。选择延迟从发出鼠标操作到看到 `file=Part0.gui` 的提交帧日志，包含进程调度与 25 ms 轮询误差。两次均为新进程，未清空系统缓存。这是单机观测，不设通过阈值。

## 复跑

从 Studio 仓库根目录执行。先按 [README](../README.md#从源码构建) 准备依赖和源码联编版。以下命令仅在新建的临时目录内安装，保留原有构建目录和用户基线。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure

work=$(mktemp -d "$PWD/build/s13.XXXXXX")
cmake --install build --prefix "$work/源码 安装"
cmake -S ../libsimple -B "$work/framework" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLIBSIMPLE_BUILD_EXAMPLES=OFF -DLIBSIMPLE_BUILD_TESTS=OFF \
  -DLIBSIMPLE_BUILD_EXTRAS=OFF -DLIBSIMPLE_BUILD_SCRIPT_LUA=OFF \
  -DLIBSIMPLE_BUILD_NATIVE_GUI=ON -DLIBSIMPLE_PLATFORM_ENABLE_ICU=ON \
  -DLIBSIMPLE_BUILD_CRYPTO=ON -DCMAKE_INSTALL_PREFIX="$work/sdk"
cmake --build "$work/framework" --target install --parallel 4
cmake -S . -B "$work/consumer" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSTUDIO_LIBSIMPLE_SOURCE_DIR= -Dlibsimple_DIR="$work/sdk/lib/cmake/libsimple" \
  -DCMAKE_INSTALL_PREFIX="$work/安装 Studio"
cmake --build "$work/consumer" --parallel 6
cmake --install "$work/consumer"
ctest --test-dir "$work/consumer" --output-on-failure
```

安装版和输入法用例须在独立 Xvfb 上执行。脚本会配置该显示的 DPI、剪贴板及窗口焦点。需要单独排查时可在安装版命令尾部追加 `--case recovery` 等用例名。同一候选构建目录的操作按顺序运行。

```sh
screen="-screen 0 3000x2000x24 -noreset -dpi 96"
profile=studio-source-target-Release.studio.json
xvfb-run -a -s "$screen" python3 -B tests/project_x11.py \
  "$work/源码 安装/bin/simple-studio" "build/$profile" --installed
xvfb-run -a -s "$screen" python3 -B tests/project_x11.py \
  "$work/安装 Studio/bin/simple-studio" "$work/consumer/$profile" --installed --dpi 192 --light
xvfb-run -a -s "$screen" python3 -B tests/project_x11.py \
  build/simple-studio "build/$profile" --case ime
```

- 输入法单独复跑，需要 `dbus-run-session`、`xprop`、Fcitx5、`fcitx5-remote`、Rime 和 `luna_pinyin`。使用独立会话总线和临时用户配置。实测输入 `nihao` 时预编辑不修改文档，空格确认后 XIM 提交“你好”，保存文件第一行为 `// 你好`。
- 字体回退单独检查。把 `examples/quality.gui` 和 `examples/quality.json` 复制到临时目录，将字体改为不存在的 `Studio S13 Missing Family`，运行下面的命令。实测报告中字体摘要与 `fc-match` 选出的 `wqy-microhei.ttc` 一致，字面索引为 1，核对 320 和 620 dp 截图的中文标题与标签均可读。

```sh
cp examples/quality.gui "$work/"
sed 's/Noto Sans CJK SC/Studio S13 Missing Family/' examples/quality.json > "$work/quality.json"
xvfb-run -a -s "$screen" build/simple-studio --preview "$work/quality.json" \
  --snapshot-only --snapshot "$work/font-check"
sha256sum "$(fc-match -f '%{file}' 'Studio S13 Missing Family')"
```

## 本轮修正与清理

- Linux 候选记录实际链接的 NativeGui 库路径。翻译工具在构建树内通过符号链接保留原有库搜索位置，安装时部署可执行文件。补齐独立 SDK 导出名下的画布、节点图和避障支持库。
- 示例宿主显式包含 `<cmath>`。更新检查器按钮命中点，修复旧测试点击工具栏间隙的问题。
- 失败时先查看 CTest 用例名、脚本步骤和末尾帧日志，再用相同主题、DPI 和 `--case` 复跑。工作台副本、快照和常规布局采样在临时目录中自动清理。核对完安装版与字体后只删除本轮 `mktemp` 创建的 `$work`，保留正式构建目录和用户保存的基线。
