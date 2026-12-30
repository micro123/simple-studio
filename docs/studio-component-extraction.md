# 共用 Studio 组件迁移

2026-12-31，基于本仓库 `3e300a8` 和 libsimple `85641458` 加本批变更。当前验证平台为 Windows x64、MSVC 19.52。
生产文档接线已迁入 libsimple 的 `WorkbenchDocuments`；相关静态编辑算法使用 `source_design.hpp`。
本记录说明产品侧保留责任，不代表实际 ATE 产品已经实现。

## 当前生产入口

- `src/project.cpp` 登记和激活文档，来源读当前版本/标题/dirty/保存资格；真实移除终态才清理产品模型。
  共享画布由 prepare_remove 移出，失败时仅在原活动文档同版恢复。
- `src/documents.cpp` 固定批量目标并逐项等待，只统计实际成功；保留固定、未保存和失败文档。
  `open_line` 与诊断统一走原文范围和版本导航。
- `src/workspace.cpp` 保留产品 workspace/recovery 格式，先恢复草稿，再等布局真实发布后按摘要恢复局部视图。
- `src/design_model.*` 删除多选树移动、Canvas 对齐和网格轨道实现；生产与测试直接调用库公开函数。
- `src/design_options.cpp` 工具结果核对原文件、文档对象、完整选区、主节点和版本，失效时提示重开工具。

没有 TextArea/CodeEditor 双缓冲迁移，没有兼容别名。UiSourceBuffer、SourceFile、工程导入、画布/预览进程、
产品汇总退出提示、助手和发布策略仍沿现有产品权威。

## 验证与限制

源码消费构建及 22 项 CTest、全新安装 SDK 消费构建及 14 项 CTest 通过。
深浅主题实窗验证文档取消/保存重开、跨组移动、固定与脏页保留、工具隐藏/归还、双草稿中断恢复、
外部修改拒绝覆盖、退出和关闭项目、设计/源码模式与缩放保留。已实际查看正常和窄窗成功帧。
真实 Windows 中文 IME 在交互桌面验证预编辑正文不变、组合期间关闭/移交受保护、取消、中文提交及一笔历史。
simple-music 当前隔离宿主 Settings 与 Rows/崩溃重启回归通过；不代表完整产品或音频验收。

公共合同、完整运行结果、首次失败与限制由 libsimple 本批 `docs/reviews/studio-component-extraction-windows.md` 统一记录。
其中更广控件测试仍有一项旧背景色断言失败，完整 Dock 实窗仍有四项 Win32 前台 focus 申请失败，未宣称全库全绿。

文档回归脚本为 `tests/workbench_documents_windows.py`，配置 `STUDIO_WINDOWS_UI_PYTHON` 可纳入 CTest；
真实 IME 为 `tests/workbench_ime_windows.py`，必须单独在交互桌面运行。复跑使用新的 `build-workbench/` 输出，
截图、JSON 和日志不入 Git。安装 SDK 第二消费样例位于 SDK 源码发行的 `examples/studio_workbench`，
以无文件路径步骤模型和 GUI 源码证明技术组合，不代替 ATE 产品持久化或验收。

实际 ATE M1/M2/M4 与运行控制、其他平台、真实设备和远程调试继续待验。
源码编辑区按需水平/垂直滚动条按用户要求留在主线之后，本次未修改。
