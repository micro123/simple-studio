# 原生助手附件 Linux 验收

2026-12-31。Studio 基线 `b4c0c02`，使用 libsimple 共享安装 SDK，默认原生助手。通用附件导入、面板及传输放在主库，Studio 直接复用，不加入浏览器附件桥。

## 设计和范围

主库先完成一次独立设计评审，通过后实施；执行评审单独检查代码和证据。图片／文本文件选择、剪贴板、文件拖入、缩略预览、移除、发送清空和失败／停止恢复由公开 AssistantPanel 提供。文件类型与限额见[助手指南](../assistant.md#原生面板附件)。SVG、PDF／Office解析、原生画布采集与真实模型识图不在本次范围。

此前“快捷键后助手仍隐藏”的自动化结论已纠正：默认设计模式下源码编辑器隐藏，不能作为输入焦点目标。对可见 CodeView 聚焦，再发送 Ctrl+Alt+H，助手正常显示；不需要修改 Dock。当前独立 SDK 消费已实际确认 `AssistantInput`、`AssistantAttach`、`AssistantPaste` 和 `AssistantSettings` 可见。

## 验证

- 共享 SDK 构建安装及 Studio 重链接通过；新SDK不含旧独立Crypto导出组，直接消费统一公开目标。
- Studio 11/11 项相关 CTest 通过，覆盖工程索引、设计、工具箱、会话编辑、画板、布局、追踪、Markdown页面及候选审阅。
- 私有 Xvfb 中通过公开自动化端点检查原生助手附件入口，捕获应用帧并实际查看，工作台正常退出；没有读取用户桌面，没有请求真实供应商。
- 主库的独立原生面板消费者2/2通过，覆盖实际回环 Responses 图文传输、会话草稿、发送清空、后续不重发、失败及跨会话取消恢复、显式忙时拒绝、剪贴板图片、内置选择器选取文件、文件拖入、读取中销毁及销毁后宿主继续存活。最终独立执行评审通过，浅深主题及340px窄窗应用帧已实际查看。

证据需复跑生成，位于 Studio `build/attachments-sdk-tests.log`、`build/attachments-studio-smoke.log` 及 `build/latest-shared-sdk-smoke/studio-native-attachments.png`；通用附件用例保存在主库 `tests/assistant_runtime`。本轮仅验证 Linux X11/Xvfb，不把结果推广到 Wayland、Windows 或真实模型。当前私有 Xvfb 主窗口走 GL 回退，不能据此验收共享 GPU 画布。

## 提交状态

独立执行评审通过，按仓库职责提交并推送；具体版本以Git历史为准。保留既有无关 `.gitignore` 修改。
