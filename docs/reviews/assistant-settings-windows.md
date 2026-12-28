# 助手供应商设置与重启：Windows 验收

代码基线：Studio `ef2713d`、libsimple `697ad5b0` 加本次助手设置变更。
环境：Windows 11 x64、MSVC Release、Ninja、WebView2、150% 桌面缩放。
其他平台及外置浏览器模式尚未验证。

## 复用与行为

设置入口使用 NativeGui 的 `FormFlyout`、`TextBox`、`ComboBox` 和 `PasswordBox`，
共享工作台菜单、命令面板与任务执行机制。配置校验调用既有 `simple-agent --config`，
不再实现另一套供应商地址和认证规则。文件提交使用 `AtomicFileWriter`；
校验期间取消或关闭表单会使旧请求失效，结果不再写入。

保存覆盖当前用户配置；外部编辑器同时编辑同一个文件的冲突合并不在本功能范围内。
重启沿现有进程 stdin 所有权协议关闭服务，等待服务与浏览器释放后重新启动。
未完成退出时显示错误并允许重试；不以强制终止或并行启动掩盖旧实例。

## 复跑

在仓库根目录、已初始化工具链的 Windows 开发终端执行。`LIBSIMPLE_SOURCE` 指向同版库源码，
`DEVTOOLS` 指向同架构的 `simple-native-devtools`，Python 需安装 Pillow。
联编应用还需按既有安装流程准备 Python 模块。每次运行使用新的输出目录。

```powershell
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
$env:PYTHONPATH = "$env:LIBSIMPLE_SOURCE/tools/automation;build/modules"
python -X utf8 -B tests/assistant_settings_automation.py build/simple-studio.exe "$env:DEVTOOLS" build-windows-embed/settings-dark
python -X utf8 -B tests/assistant_settings_automation.py build/simple-studio.exe "$env:DEVTOOLS" build-windows-embed/settings-light --light --new-config
```

测试创建隔离工程、用户配置和状态目录，只使用无效域名、回环地址及测试密钥。
不向供应商发送模型请求。SQLite 中的固定问答用于核对重启后的数据保留。
日志、配置副本及截图输出到指定的忽略目录，需要复跑生成，不作为仓库附件交付。

## 功能与 UI/UX 检查

验证覆盖配置保存后进程 ID 变化、实际加载的模型、会话和问答保留、手动重启、
错误地址拒绝、取消保留原配置、环境变量认证、密钥掩码、不回显原密钥、留空保留、
切换服务地址时拒绝沿用旧密钥、损坏配置恢复及临时候选清理。
分别覆盖显式 `STUDIO_AGENT_CONFIG` 和无文件时从环境默认值创建用户配置。

实际查看深色和浅色设置画面及助手页面，核对标题、正文和按钮间距、文字对比、
输入框对齐、认证选项层级、禁用状态、密钥掩码、焦点和键盘操作。
实际从视图菜单打开设置，Tab 从服务地址进入模型输入，Escape 关闭表单并返回助手面板。
原型检查曾发现标题重叠及已显示面板再次 show 的错误，已修正；
浏览器延迟获取焦点时也避免将焦点移出当前设置浮层。

Windows 全量构建通过，17 项 CTest 全部通过；供应商设置专项覆盖以上功能流程。
深色显式配置与浅色首次创建默认配置均执行专项；UI/UX 由实际画面和交互检查确认，
不以构建通过、截图存在或生成字段代替人工验收。

保存仅证明配置通过既有语法和认证规则，不证明服务可达、供应商密钥有效或模型支持工具调用。
环境变量来自 Studio 的启动环境，修改系统环境后需要重新启动 Studio。
