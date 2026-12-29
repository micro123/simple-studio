# 共享 GPU 画布 Linux 验收

## 基线与结论

Studio `0388392`、libsimple `697ad5b0` 加当前工作区改动。
先完成[方案与静态评审](../design/shared-gpu-canvas.md)，再实施库层与工作台迁移。
本报告覆盖 Linux 共享 GPU 画布专项；不替代整个 Studio 的全量回归或 Windows 验收。

Linux X11、Wayland 的共享 GPU 画布与完整编辑／运行流程通过；安装目录的 Python 浅色流程通过。
GPU 主路径采用同设备 Vulkan 外部内存，生产、交接、消费期间没有逐帧 CPU RGBA 读回。
导出与导入各有 GPU 复制及同步等待，不宣称零复制、异步图像池或实时帧率。

## 实现

- 完整离屏 Application / Window 保留 Runtime、异步任务、脚本、设计诊断及窗口 GPU 服务。
- Studio 与 worker 链接并注册 `native_gui_gpu`，普通中央画布不再依赖 NativeViewHost。
- `export_canvas_texture` / `import_canvas_texture` 核对设备 UUID、格式、分配与所有权。
  Linux 通过已验证本地 IPC 交付 fd；源进程退出后，宿主仍持有自身的不可变 GPU 图像。
- ExternalView 复用成功呈现几何、裁切、文字会话与语义桥；跨窗口先准备目标设备图像再提交。
- 鼠标、滚轮、键、文字及预编辑转发到工作进程；系统 IME 留在 Studio，worker 提供候选锚点。
  纯文本剪贴板使用外层系统选择与离屏快照接合。
- 临时页面与输入命令使用库的用户私有运行目录，退出后撤销会话目录，不在项目目录生成输入文件。
- 画布 DPI 与缩放同步到工作进程像素密度；设计诊断、拾取及边框应用同一坐标变换。
- 修复首次本地布局尚未完成时的节点映射不一致，避免属性来源面板解引用缺失节点。
  进程在纹理交接期间退出时，保留异常退出诊断和恢复入口。

## 验证结果

测试环境具有真实 Vulkan GPU、外部内存及硬件加速的私有 Wayland 合成器。
X11 流程通过该私有合成器中的 Xwayland 执行。全部测试使用独立显示与输入设备。

| 检查 | 结果与实际范围 |
| --- | --- |
| 构建 | GCC Release 的 simple-studio、worker、共享画布探针通过 |
| GPU 内容 | 真正的 GpuSceneView 三角形绘制、转发滚轮相机更新通过 |
| 跨进程资源 | fd 交付、等待生产进程退出、GPU 导入与合成像素校验通过；导出截图计数为零 |
| 设备检查／DPI | 错误设备 UUID 拒绝，离屏 1.5 倍像素比例通过 |
| 跨窗 | GPU ExternalView 移入同 Application 另一窗口后，重新合成的像素校验通过 |
| 原有离屏回归 | 7 个用例、361 条断言通过 |
| X11 | Lua 深色完整流程通过，使用真实私有鼠标／键盘输入与 F6 返回工作台 |
| Wayland | Lua 深色、Python 浅色完整流程通过；中文原子文字提交经过宿主 ExternalView 转发 |
| 编辑与状态 | 缩放拾取、运行态输入保留、多次属性修改、非法值拒绝、撤销／重做、源码保存通过 |
| 页面与脚本 | 导入组件定义保存、停止后结构编辑、下一次运行使用新脚本、崩溃重启及草稿／历史保留通过 |
| 安装闭包 | 刷新安装产物后，安装目录中的 Python 浅色完整流程通过 |
| 独立预览 | 原生独立预览在 Xvfb 中 Vulkan 呈现被拒绝后，正常选择 GL 并呈现首帧 |
| 助手 | X11 与 Wayland 的 CEF 输入、剪贴板、浮动／归位／隐藏／重开、草稿、重试及退出通过 |
| 公共头与库存 | Clang 公共头语法、源／头归属库存、头布局检查及 diff whitespace 检查通过 |

旧 Xvfb 不提供当前硬件 Vulkan 呈现所需的 DRI3；嵌套在 Xvfb 上的软件 Niri 也不能正确导入该
GPU 的缓冲。本次将 Wayland 助手测试接到硬件加速的私有合成器，并修正 1.5 倍输出时虚拟输入
设备的逻辑坐标。没有以静默 CPU RGBA 回退把这些测试标为 GPU 通过。

## UI / UX

实际查看了深色编辑／运行画布、浅色运行工作台及 1.5 倍 Wayland 助手浮窗截图。
共享页面同时出现在框架截图和实际桌面合成中；画布裁切、缩放、选择边框、主题和宿主工具区
分层正常。运行时草稿保留、结构工具禁用、错误后的恢复提示及返回工作台焦点已结合交互核验。
窄属性栏中的长字段／说明裁切属于既有布局限制，详见前一份 Linux 验收报告；本次没有全局改版。

## 复跑

```sh
cmake --build build --target simple-studio studio-shared-canvas-tests -j 6
ctest --test-dir build -R '^studio_shared_gpu_canvas$' --output-on-failure

python3 -B tests/shared_canvas_linux.py build/simple-studio <libsimple-source> build/gpu-canvas-wayland \
  --language python --light --compositor <compositor> --controller <controller> --input-driver <input-driver>
python3 -B tests/shared_canvas_linux.py build/simple-studio <libsimple-source> build/gpu-canvas-x11 \
  --x11 --native-input --compositor <compositor> --controller <controller> --input-driver <input-driver>
```

Wayland 助手 CTest 需要配置 `STUDIO_ASSISTANT_WAYLAND_INPUT_DRIVER`、
`STUDIO_ASSISTANT_WAYLAND_COMPOSITOR` 和 `STUDIO_ASSISTANT_WAYLAND_CONTROLLER`。
安装产物验证可把首个参数改成安装目录中的二进制，另以 `--devtools <devtools>` 指定验证工具。
日志、JSON 和截图位于忽略的 `build/gpu-canvas-*`、`build/assistant-wayland-artifacts`，需要复跑生成。

## 限制

Windows opaque HANDLE 与命名管道复制分支已实现，但尚未在 Windows 构建或运行。
当前纹理传输要求同一 Vulkan 设备；GL/Vulkan 互操作、跨 GPU 与异步图像池没有实现。
宿主只有 GL 时明确报告共享纹理能力不足；不据此静默关闭 GPU 控件。
软件后端的文件映射像素模式已接入，但本次没有单独模拟全无 GPU 环境。
GPU 内容专项采用 GpuSceneView；Chart3DView、ShaderView 复用完整窗口服务并完成注册，
本次未分别进行复杂业务内容及性能压力验收。真实系统中文 IME 候选交互也未在本轮单独验收。
此前全量 Studio 回归中的旧坐标／状态断言问题不在本报告的通过范围。
