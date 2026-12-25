# M9 从项目中心发布 Windows 应用

使用 [M8 开发包](m8-windows.md)。先保存打开的文档，再进入项目中心。只对可信工程执行打包和回归。点击发布配置只读取文件，不启动业务脚本。工作台入口会拦截未保存文档，中心会列出待应用的变更。独立打开的外部编辑器不提供未保存状态。

项目使用根目录的 windows-x64.json。缺省展示 [M6 默认值](../examples/windows-x64.json)。在命令框输入以下任一行，点击预览并核对差异，再应用变更。路径允许空格，命令取字段后的整段文字。

```text
release version 1.0.1
release output build-release-windows
release runtime runtime-a;runtime-b
release python %STUDIO_PYTHON_HOME%
release plan tests/release.json
release observe count,stats,action,summary
```

- 打包会先检查资源、脚本插件与 SDK。主机和 SDK 使用同次构建。部署会校验最近一次成功包并在独立目录启动。回归按指定的 S23 计划执行两轮，保留运行文件摘要和用例状态。原生项目不传 observe。
- 取消会终止本次 Windows 作业，活动进程数归零后恢复操作。每次执行创建新目录，成功打包后才更新 latest.txt。日志显示当前会话最近一次的输出，完整日志在对应目录的 release.log、result/status.json 和 run-N/results 下。
- 主题随工作台启动，也可用明暗切换。缩小窗口后滚动查看其余区域。

## Windows x64 实测

Studio `7bbd4b3` 后的工作树，libsimple `83882d14`，MSVC Release。用同次构建的独立 SDK，设置 STUDIO_SDK 指向 lib/cmake/libsimple。在开发终端运行以下命令，第二个参数为新目录。

```powershell
python -B tests/release_panel_win32.py build-m6/M9/bin build-m6/verify9
python -B tests/release_errors.py $env:LUA_ZIP
```

项目中心实窗完成原生 Dashboard、Lua 和 Python 计数器、混合波形和账本打包及十轮交互。核对了启动文件、ZIP 摘要、版本与报告，Lua 另外执行部署、取消和重试，旧包保留。M6 八个故障均在预期阶段失败。检查了深浅主题、按钮标题居中、Tab 焦点、鼠标、缩小窗口及状态反馈。早期测试复现旧 SDK 混用导致原生应用退出异常，已增加同批运行库检查。SDK 安装时还修正了依赖搜索目录不全、变量换行及重复 DLL 许可扫描。
