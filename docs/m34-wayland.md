# M34 原生 Wayland 桌面验收

2026-12-26，Arch Linux x86_64，Release 源码联编。Studio 基于 `b2b8738`，libsimple 基于 `8acf506b`，两边都包含本轮修改。项目中心、工程运行和示例启动器沿用 libsimple 的后端选择。设置了 `WAYLAND_DISPLAY` 时框架优先选择 Wayland，仍可用 `LIBSIMPLE_PLATFORM_BACKEND` 显式指定后端。X11 自动化继续在私有 Xvfb 中运行。

后续 [M36–M38 项目联调](m36-m38-live.md)在同一用例增加账本跨屏组合输入与更新等待，并在 GTK Portal 取消、保存和打开期间更新规则。

## 会话和覆盖范围

| 环境 | 验证方式 |
| --- | --- |
| Sway 1.12、wlroots 0.20、Pixman | 启动真实合成器，使用两个虚拟输出和协议虚拟键鼠。关闭 XWayland，移除 DISPLAY 与后端覆盖，按 Sway 窗口树核对 xdg-shell。临时用户目录、会话总线、输入法、剪贴板和工程均与登录桌面隔离。 |
| 输出一和输出二 | 输出一为 1440 × 900，100%。输出二先用 2880 × 1800，200%，再用 2160 × 1350，150%。两个输出的逻辑尺寸相同。 |
| niri 26.04 登录桌面 | 只读核对两个物理输出均为 100%，确认存在 text-input-v3、fractional-scale 与 xdg-foreign v2。未修改桌面设置，未在物理屏上复跑交互矩阵。 |

## 验收结果

| 场景 | 检查与结果 |
| --- | --- |
| 中文组合输入 | 用 Fcitx5 拼音输入 nihao。预编辑期间文档保持未修改，空格提交后保存，读回首行为 `// 你好`。协议日志中相同操作的预编辑事件由 4044 次降至 10 次，测试另设上限以发现反馈循环。 |
| 剪贴板 | 从 wl-copy 粘贴带空格和间隔号的 UTF-8 文本，保存后由编辑器全选复制，用 wl-paste 与磁盘文件逐字节比较。 |
| 跨屏与弹窗 | 同一工作台往返两个输出，逻辑尺寸保持 1080 × 740。检查 100%、200%、150% 下对应的 1080 × 740、2160 × 1480、1620 × 1110 缓冲区更新。对快速打开弹窗检查边界、筛选框与首条结果的位置，再点击并核对实际打开的文件。 |
| 设计器拖放 | 在 200% 输出选中按钮，从 132 × 28 dp 调到 174 × 44 dp，撤销后从工具箱拖入按钮。保存并检查新节点和原始宽度。 |
| 系统文件选择器 | 经项目工具运行 Python 账本，用独立 D-Bus 上的 GTK Portal 实际取消、保存、打开。路径含中文与空格，核对 CSV 的表头、两条记录及再次导入后的四行 SQLite 数据。 |
| 示例启动 | Python 和 Lua 示例各用原生会话渲染两帧并正常退出。 |

另用 libsimple 的 `libsimple_native_gui_drag_drop_cpp` 验证原生跨窗口 Move。检查从 start_drag、drop、finish 到 dnd_finished 的协议顺序，并查看接收端文本与源端清空结果。此项为独立框架样例检查，工作台内拖放由设计器用例覆盖。未增加向工作台拖入外部文件的业务操作。

## 框架复现与修复

- 独立 `native_gui_text_driver` 可复现已有键盘焦点但新建 text-input 对象没有收到 enter。框架在窗口首次映射前订阅，切换编辑目标按启用序号隔离迟到结果，光标矩形不变时省去重复提交。协议夹具覆盖旧结果丢弃与同一会话内光标移动后的合法提交。
- 仅创建平台窗口并调用 `DesktopServices::select_file` 即可复现缺少父窗口标识。框架通过 xdg-foreign v2 异步导出顶层窗口，沿用现有 Portal 接口。合成器缺少协议、令牌尚未就绪或服务不可用时，请求仍可能被拒绝。
- 文件选择完成后曾出现账本持续忙碌。独立的手动调度器用例让第一次计时回调先于注册返回，复现了下一轮定时器被覆盖的问题。现在每次续接独立持有连接，第三次轮询能如期完成。

## 回归记录

原生 Wayland 用例连续通过三轮。Studio 共 36 项，首轮通过 31 项，其余 5 项 X11 用例分批复跑通过。项目中心测试现在等待预览完成、按钮可点击再应用变更。设计器测试在只读编辑后打开资源面板，从下一帧检查文档仍未修改。性能回归沿用原有采样帧序号要求。

复跑时，X11 设计器从双向切到单向绑定的步骤曾两次超时，未观察到文档变为已修改。之后该场景单独连续通过三轮，设计器整组也连续通过三轮。保留了保存后检查旧写回事件已移除的断言，超时原因尚未确定。

libsimple 的 9 项 Wayland 协议测试、3 项桌面 D-Bus 测试和 `script_presentation` 均通过。单独运行 `script_runtime_tests.cpp` 的 22 个用例，747 个断言通过。本轮未跑完整的框架测试集。

## 复跑

先按 [Linux 联编说明](linux-source-validation.md)准备依赖。需要 Sway、swaymsg、grim、wl-clipboard、Python Pillow、Fcitx5 及拼音、D-Bus、gdbus、xdg-desktop-portal 和 GTK Portal。使用普通用户运行，确保 Wayland 协议包提供 xdg-foreign v2 和 text-input v3。测试使用 GTK 文件选择器的按钮位置，其他 Portal 实现需单独验收。

在 Studio 仓库根目录执行。已有框架测试构建时可直接指定其中的输入驱动。

```sh
cmake -S ../libsimple -B ../libsimple/build-wayland -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DLIBSIMPLE_BUILD_TESTS=ON \
  -DLIBSIMPLE_BUILD_PLATFORM=ON -DLIBSIMPLE_PLATFORM_WAYLAND=ON
cmake --build ../libsimple/build-wayland --target libsimple_native_input_driver \
  libsimple_wayland_decoration_tests --parallel 4
ctest --test-dir ../libsimple/build-wayland -R '^platform_wayland_' --output-on-failure

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSTUDIO_LIBSIMPLE_SOURCE_DIR=../libsimple -DBUILD_TESTING=ON \
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON \
  -DSTUDIO_WAYLAND_INPUT_DRIVER="$PWD/../libsimple/build-wayland/bin/libsimple_native_input_driver"
cmake --build build --parallel 6
ctest --test-dir build -R '^studio_desktop_wayland$' --output-on-failure
```

输入驱动路径为空时不注册这项测试。全套回归的语言服务配置见 [M32 与 M33](m32-m33-linux.md)。本轮未覆盖实体键鼠、其他合成器的交互矩阵、独立 SDK、安装包、ARM64 或 Windows。
