# Linux 助手 Dock 验收

2026-12-28，Linux x86_64 源码联编，CEF 151。实现前完成[接入设计与静态评审](design/assistant-dock.md)，实测发现的焦点、剪贴板和有限视口问题分别补充评审后修正。

## 已通过

| 项目 | 实际检查 |
| --- | --- |
| 服务交接 | 私有 stdout 就绪地址、重复入口更新上下文、无外部浏览器、owner stdin 关闭后服务退出 |
| X11 | 实际输入、纯文本复制／剪切／粘贴、浮动／回停靠／隐藏／重开、草稿保留、浮层输入区可见、正常关闭 |
| Wayland | 私有 Niri 桌面，1.5 倍输出比例；原生虚拟键盘与指针操作，覆盖同一组 Dock、草稿、剪贴板和关闭检查 |
| 中文输入 | 私有 Fcitx5／Rime 与 X11 XIM；实际输入 nihao、显示预编辑并提交“你好” |
| 故障恢复 | 终止测试项目的 Agent 服务，面板显示重试入口；重新创建服务及浏览器成功，最后正常退出 |
| 安装重定位 | CMake 安装后移动到含空格的新目录，再跑实际助手、Dock、剪贴板、重试与退出检查；libcef 和适配器从安装树加载 |
| 既有功能回归 | 41 项常规 CTest：38 项通过，3 项因未配置语言服务跳过。浅色 192 DPI 一项首次未等到菜单结果，单独复跑通过 |
| 最终专项 | 助手 X11、Wayland 与 Agent 的项目、审阅、知识库、启动交接检查全部通过；格式及补丁空白检查通过 |

截图已实际打开检查。验收额外检查浮动时输入区位于外框内，避免只有语义值正确而实际正文被裁切。窗体关闭前销毁／解除浏览器借用；收到 OnBeforeClose 后才关闭引擎与 Application。

## 复跑

```sh
cmake -S . -B build -DCEF_ROOT=/path/to/cef_binary
cmake --build build --parallel 6
ctest --test-dir build -R 'studio_assistant_dock_|^studio_agent_' --output-on-failure
```

Wayland 专项另需 Niri、wl-paste 和框架测试目标 `libsimple_native_input_driver`，配置 `STUDIO_ASSISTANT_WAYLAND_INPUT_DRIVER` 为该程序路径。X11 专项需 Xvfb、xdotool、xclip、ImageMagick、PyGObject 和 AT-SPI。中文补充检查：

```sh
xvfb-run -a -s '-screen 0 1440x1000x24 -noreset -dpi 96' \
  python3 -B tests/assistant_dock_x11.py build/simple-studio ../libsimple \
  build/assistant-ime-artifacts --ime
```

日志与截图保存在忽略的 `build/assistant-*-artifacts` 和 `build/assistant-*.log` 中；私有鉴权地址不写入验收记录或工作区。

## 范围

本次默认 CPU 离屏，浮动沿 Studio 已有 Overlay 策略。没有把 DMA-BUF 或系统顶层浮窗作为 Studio 的已接入能力。隔离验收显式关闭 CEF 沙箱；默认沙箱下的生产环境配置另行按部署环境验证。未连接真实模型供应商，Agent 问答与审阅使用现有本地模拟测试。Wayland 中文输入法未在此次 Studio 专项重测。Windows 未实施此接入，也未重新验收。
