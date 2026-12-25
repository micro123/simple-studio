# M24 Windows 实际项目验收

Studio 4a684d6 加本阶段草稿恢复及验收脚本，libsimple 753ccb9d，simple-music 8a7c3f5 工作区已有联调构建。Windows 11 x64，150% 物理桌面，MSVC Release。使用 [M23](m23-windows.md) 的构建和发布步骤，最终工作台名为 Studio24Final，交付目录为 build-m6/delivery24final。恢复提示修复后重新打包工作台，复用同一 SDK 和五个已完成两轮回归的独立应用包。交付清单由工具生成，保留在构建目录。

## 复跑

使用交互式桌面和新的输出目录。音乐工程需启用测试、静音和自动化，指定测试页面目录、预览宿主及候选配置。分析示例需将对应构建的 DLL 目录加入进程 PATH。

```powershell
$exe = 'build-m6/Studio24Final/bin/simple-studio.exe'
python -B tests/recovery_win32.py $exe
python -B tests/self_host_win32.py $exe build-m6/self24final
python -B tests/project_music_preview_win32.py $exe $env:MUSIC_GUI $env:MUSIC_PREVIEW build-m6/music24final
python -B tests/project_music_win32.py $exe $env:MUSIC_PROFILE
python -B tests/analysis_win32.py $exe "$env:LAB_BUILD/bin/libsimple_native_gui_analysis_workbench.exe" build-m6/lab24b
ctest --test-dir $env:LAB_BUILD -R '^native_gui_(analysis_workbench|source|runtime_ui)$' --output-on-failure
python -B tools/windows_delivery.py build-m6 build-m6/Studio24Final.zip build-m6/sdk23 build-m6/delivery24final --samples build-m6/samples24
```

## 实窗和功能结果

- [x] 记账。Python 独立包第一轮在编辑窗保存新分类和金额，第二轮用 SQLite 核对持久化。取消打开和保存均未改变记录。导出至中文空格路径，重新导入后新增记录数符合预期。实看主窗、编辑窗、列表与页脚。导入六行后列表在自己的区域滚动，两枚 CSV 按钮完整保留，未挤出底部。两个计数器分别验证 Lua 和 Python，未将 Lua 计数器当成完整账本。
- [x] 播放器。在隔离资料中验证设置与音效页的中英文、深浅主题、输出设备下拉、均衡器预设和拖动读数。实看菜单层次、标签与滑块、备用尺寸和按下读数。草稿重启预览，撤销后原文件字节一致。实跑 F11 拾取、F4 返回设置源码、F2 三步回归。故意请求不支持的动作，确认定位到失败节点。独立进程把音量从 65 改成 37，断言 38 失败后改回正确断言，最后恢复 65。未动日常资料。
- [x] 仪器分析。用安装版修改真实 AnalysisWorkbench.gui 副本中的运行按钮文字，保存并从副本启动原生分析程序。实看重新运行分析、波形缩放、视口选区、频谱、时频色标、眼图和历史。主通道 16384 点，初始 RMS 1.00166 V，频率 1593.53 Hz。切换页签后曲线、坐标、单位和选中状态可辨。框架分析工作台两例 111 项断言通过，覆盖参数冻结、归档重开和导出。训练信号来自软件，未连接物理采集设备。该程序使用配套运行库，未纳入五个独立应用 ZIP。
- [x] Studio 自身。副本内把 Chrome 深色背景从 #1c2029 改为 #174347，撤销、重做、保存，逐字节比较，执行 studio-ui 目标，重开后在新预览进程检查目标色像素。实看标题栏、侧边栏和状态栏变色，图标及工具文字清晰。由外部 CMake 执行资源重建，预览不装载工作台控制器。另复现提取后异常退出，修复实例误报未知控件、恢复提示被覆盖，复测冲突未覆盖外部文件。
- [x] 本机持续回归。Studio CTest 11 项通过，框架源码、运行时与分析三个测试目标通过。搬移、独立工具、七份 ZIP 和共享 DLL 核验通过。截图和日志由上述命令重建，未提交运行产物。
- [ ] S29 仍需独立全新 Windows。当前只在开发机执行了受限环境启动和两轮应用交互。
- [ ] S30 仍需 100% 和 200% 物理桌面复测。当前会话只能证明 150% 实测结果，未执行其他平台验收。
