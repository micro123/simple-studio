# M15 脚本简化与 Windows 验收（未完成）

M11～M15 以 `0d6ff9b` 的设计和 `62ee0cd`、`bc96bde`、`94a32cb`、`3c93c36`、`95a82dd` 的阶段提交为基线。

## 工具原型（M11～M15 均未验收）

- Python `Model` 支持字段自动描述、`@action`、属性写回和普通宿主使用。
- `ObservableList` 支持独立实例、增删改后的快照通知。
- 模型提供异步文件和普通服务适配器，取消和错误由宿主继续负责。
- 三文件工程静态创建入口生成 `app.json`、`Main.gui` 和脚本入口。静态检查不执行脚本。
- 设计文档明确 GUI 与普通程序复用同一脚本模型，旧 descriptor 继续作为底层输入。

## 原型检查

```powershell
python -B tests/m15_script_acceptance.py
ctest --test-dir build-m6 --output-on-failure
```

四项 Python 原型测试只覆盖工具层。M10 的安装包、实窗与发布结果不能证明新脚本可运行。原始 Python 计数器依赖工具目录且缺少后端要求的 ABI 声明，不能据此认定已接入。Lua `simple.model`、GUI 双向绑定、全量账本迁移和 C++ 服务任务仍属于后续实现范围，不能把当前切片结果当成全量迁移完成。

## 限制

当前简化层是 Studio 工具侧的最小实现。它还没有替换 libsimple 后端的底层 descriptor ABI，也没有把所有旧脚本自动迁移到新 Model 语法。M15 的 Windows 全新系统和 100%/200% 物理缩放限制沿用 M10 记录。
