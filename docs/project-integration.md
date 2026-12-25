# 为 NativeGui 项目接入 Studio

先确定想做的工作。只有需要运行项目代码时才指定宿主或候选程序。现有应用保留自己的构建系统和 SDK。

| 目的 | 所需输入 | 如何验证 |
| --- | --- | --- |
| 查看、编辑和保存源码 | 本地项目根和相对入口 | 从一处组件引用按 F12，再用 Alt+B 返回 |
| 预览自定义控件 | 项目提供的可信预览宿主、样例数据和资源 | 按 F7，用未保存修改确认加载的是草稿 |
| 检查已启动的应用 | 目标显式发布的应用 ID 和端点 | 刷新窗口树，选中有声明的控件，按 F4 |
| 构建和调试 | 已配置构建目录及受信任的候选文件 | 按 F11 核对 PID、配置和文件摘要 |
| 运行语义回归 | 匹配该应用的 D7 文件、稳定控件标识和动作授权 | 按 F2 核对步骤数，故意改错一个预期再核对声明 |
| 比较视觉基线 | 候选中的视觉计划和已有基线目录 | 按 Shift+F2，逐组查看差异图和待复核项 |

## 项目和预览

```powershell
./build/simple-studio.exe --project $env:GUI_ROOT --entry Main.gui
./build/simple-studio.exe --project $env:GUI_ROOT --entry Main.gui --preview-host $env:PREVIEW_HOST
```

源码索引只覆盖当前入口及其导入。先解决缺失、循环和重名组件。自定义控件未注册时会有待核对项。宿主应复用应用本身的控件注册和资源，提供可重复的样例模型，避免连接实际账号或改变业务数据。需要独立 SDK 构建、正文滚动和只读资源包时，见[播放器两页预览与持久化回归](s5-integration.md)。基础接入参考 [电平控件宿主](../examples/preview-project/host.cpp)、[S2 配置合同](s2-project-preview.md) 和 [S3 资源及双组预览](s3-properties.md)。

## 实际运行的应用

```powershell
./build/simple-studio.exe --project $env:GUI_ROOT --entry Main.gui --application $env:APP_ID
```

- 应用自行管理 `AutomationEndpoint` 生命周期。普通运行保持调试关闭。只有需要拾取、高亮或追踪时才在授权的调试会话中开放检查控制。
- F4 需要本地 `.gui` 声明身份。对含导入的页面，在应用加载后使用 `UiDocument::freeze_imports()` 并用返回的文档实例化。工作台根、入口和依赖要与目标实际加载的文件一致。
- 打包资源的虚拟文件名不能直接决定本地编辑路径。应用可以为测试进程指定本地 GUI 源码目录，并保留其他资源的正常挂载。参见 [播放器联调](s5-integration.md)。

## 构建和测试

在定义可执行目标后引入 [StudioCandidate.cmake](../cmake/StudioCandidate.cmake)。使用安装包时，将下例的 `STUDIO_SOURCE_DIR` 指向安装目录内的 `share/simple-studio`，该目录也提供回放模板和 Windows 依赖检查脚本。以下例子假定 `monitor_app` 已经支持这些启动约定，且已经为相同应用录制 D7 文件。

```cmake
if(BUILD_TESTING AND STUDIO_SOURCE_DIR)
  include("${STUDIO_SOURCE_DIR}/cmake/StudioCandidate.cmake")
  studio_candidate(monitor_app
    APPLICATION example.monitor
    TEST "${CMAKE_CURRENT_SOURCE_DIR}/tests/monitor.py"
    ARGS "{entry}"
    ENVIRONMENT "MONITOR_TESTING=1"
                "MONITOR_DATA=${CMAKE_CURRENT_BINARY_DIR}/test-data/$<CONFIG>")
endif()
```

`ENVIRONMENT` 接受独立的 `NAME=value`。只给应用子进程增加或覆盖变量，父进程和构建工具继续使用启动时的环境。配置文件包含明文，避免填入任何秘密或真实业务凭据。可选 `SDK` 指定实际部署的 NativeGui 库。测试模板可通过 `studio_configure_test(template output)` 注入和录制器相同的 Python 回放程序。

```powershell
./build/simple-studio.exe --project $env:GUI_ROOT --entry Main.gui --candidate $env:STUDIO_CANDIDATE
```

候选文件由 CMake 生成，路径与当前机器及配置有关，不要提交。启动前准备好目标所需工具链，F11 或 F2 会调用 CMake 构建目标。使用与界面语言无关且在当前窗口唯一的 AutomationId，支持的步骤及限制见 [S4](s4-run.md)。需要验证真实鼠标滚轮、键盘路由或视觉表现时，另外安排原生输入和画面检查。

## 为候选配置视觉比较

在上面的 `studio_candidate(...)` 调用中，紧接 `TEST` 参数添加以下两项。两项需要同时提供。计划格式见 [D5 批量预览](d5-preview.md)。

```cmake
    VISUAL_PLAN "${CMAKE_CURRENT_SOURCE_DIR}/tests/quality.json"
    BASELINE "${CMAKE_CURRENT_BINARY_DIR}/quality-baseline"
```

重新配置 CMake 以更新候选。首次创建基线时，让 `VISUAL_PLAN` 和 `BASELINE` 两个环境变量分别指向上述计划文件和待创建的目录。

```powershell
./build/simple-studio.exe --preview "$env:VISUAL_PLAN" --snapshot "$env:BASELINE" --snapshot-only
```

在带候选的工作台中按 **Shift+F2** 比较磁盘页面。**Ctrl+F2** 切换结果面板。视觉比较不需要启动业务程序，独立于 F2 的语义步骤。手写候选时，`visual.plan` 与 `visual.baseline` 的相对路径以候选文件所在目录为准。详见[测试管理](s10-results.md)。
