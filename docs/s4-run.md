# S4 构建、运行与回归

## 跑通示例

在 Studio 仓库根目录按 [源码构建说明](../README.md) 配好 Release 构建目录，下面使用 `build-s1`。Windows 上从可用的 MSVC 开发环境运行，保留配置构建时使用的工具和依赖路径。示例需要 `BUILD_TESTING=ON`。

```powershell
cmake --build build-s1 --target simple-studio studio-source-target
./build-s1/simple-studio.exe --project examples/run-project --entry Main.gui --candidate build-s1/studio-source-target-Release.studio.json
```

打开工作台只显示候选文件名。选择任务后才会构建和运行。

| 操作 | 工作台行为 |
| --- | --- |
| F11 调试 | 构建目标、启动程序并连接其 NativeGui 控件检查器。可继续使用拾取、源码定位与追踪功能，具体能力由应用授权决定 |
| F2 回归 | 构建、启动，执行配置中指定的一条 D7 测试，再把同一进程交给检查器 |
| Shift+F11 或“结束” | 取消当前任务，或关闭关联检查器并终止 Studio 启动的目标进程。不会保存目标程序里的数据 |
| 关闭检查器 | 保留运行中的候选。需要再次连接时在工作台结束并重新启动 |
| F5 成功重读或退出工作台 | 结束本次候选。S2 预览的“停止”按钮只控制预览 |

两种启动都读取磁盘文件。希望验证当前修改时先保存，检查未保存的效果可用 F7 预览。候选运行期间不能重复启动。

示例的五步是等待 `Monitor` 可见、切换、确认选中、把 `Gain` 设为 43、断言按步长 5 对齐后的值为 45。要查看失败路径，可把构建目录生成的 `monitor.py` 中最后一项预期从 `"45"` 暂时改为 `"40"`，再按 F2。工作台会报告第 5 步的预期值和实际值。检查器展开并选中 `Slider Gain`，工作台打开 [Mixer.gui](../examples/run-project/Mixer.gui) 第 5 行，选中 `Slider`。结束后恢复预期值再跑一次。自动化使用临时副本完成同样的验证。

## 给已有项目生成候选配置

从受信任的本地项目引入 [StudioCandidate.cmake](../cmake/StudioCandidate.cmake)，在已有可执行目标之后调用。下面假定项目已经定义 `monitor_app`，且由 D7 为该应用导出了 `tests/monitor.py`。

```cmake
include("${STUDIO_SOURCE_DIR}/cmake/StudioCandidate.cmake")
studio_candidate(monitor_app
  APPLICATION example.monitor
  TEST "${CMAKE_CURRENT_SOURCE_DIR}/tests/monitor.py"
  ARGS "{entry}" --studio-run)
```

- 配置项目时设置 `STUDIO_SOURCE_DIR` 指向 Studio 源码根。生成文件位于调用处的构建目录，文件名为 `<目标>-<配置>.studio.json`，其中包含本机绝对路径，留在构建目录。把它传给 `--candidate`，同时提供 `--project` 和 `--entry`。已有进程仍使用独立的 `--application` 入口。
- `ARGS` 按独立参数传递。单独的 `{entry}` 会替换为入口文件的绝对路径，工作目录是项目根。示例的 `--studio-run` 由示例应用识别，其他程序按自己的启动方式填写。目标进程需直接发布调试端点，`APPLICATION` 与 `ENDPOINT` 要和应用及录制文件一致。默认端点为 `native-gui`。
- 默认版本为 CMake 的 `PROJECT_VERSION`，可用 `VERSION` 指定。默认取可执行文件旁的 NativeGui 动态库，部署位置不同可用 `SDK` 指定实际库文件的绝对路径。工作台显示目标、构建配置、版本、PID，以及应用文件、SDK 文件和入口及导入文件的摘要前 12 位。这些值来自启动前的磁盘文件。未读取进程已加载模块清单，资源摘要不覆盖外部图片、字体或翻译包。
- 只使用信任的构建树、配置和目标程序。可用 [ENVIRONMENT](project-integration.md#构建和测试) 为应用设置测试环境，变量保存在本地候选文件中。工作台直接执行 `cmake --build`，沿用已有缓存和当前环境。构建限时 5 分钟，启动后等待端点最多 10 秒。已占用的端点会阻止启动。连接前后核对进程、端点所有者和端点身份，工作台的检查器锁定该连接。
- 回归需要唯一、稳定的窗口和可区分的控件 ID。应用需授权所用语义动作。工作台只读取 D7 原样导出的头和步骤区，校验全部步骤后通过框架语义客户端执行，忽略 Python 执行体。支持等待可见、激活、切换、设值、开关和数值断言。观察可重复，写操作只发送一次。脚本上限 1 MiB，候选配置上限 64 KiB。
- 失败时用窗口、场景和节点身份匹配检查树。整窗样本截断时，项目工作台可按原目标身份重新读取独立子树，见 [S5.1](s5-integration.md)。缺失或重复标识、过期节点、仍被截断的样本不会触发猜测定位。源码与运行时版本不一致时沿用 S1 提示并保留草稿。构建失败、配置变化、连接错误或无效脚本会结束本次任务。

## Windows 验收

基线为 Studio `c1a7638` 加本轮变更、libsimple `113b7bc0`，Windows x64、MSVC Release、Ninja。桌面测试使用 Python、pywin32 和可交互桌面。

```powershell
cmake --build build-s1 --target simple-studio studio-source-target studio-project-tests studio-layout-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_run_win32.py build-s1/simple-studio.exe build-s1/studio-source-target-Release.studio.json
```

- 两项 CTest 通过。[桌面脚本](../tests/project_run_win32.py) 在含中文和空格的临时目录、深浅两种主题下验证了既有实例占用、正常回归、构建失败不启动旧文件、断言失败定位、目标自行退出、非法数值、取消、调试、保留草稿、资源变更和退出清理。S1 至 S3 桌面脚本复跑通过。
- 实看 1080 × 740 和 920 × 560 dp 工作台及检查器。检查了按钮间距、状态与版本行、主题对比、键盘启动、鼠标命中、运行中禁用、失败节点展开、源码选区和两个窗口的层级。最小窗口下示例版本行可读，结束后可重新启动。较长提示使用可滚动文本。没有新增图标。
- 验收目标为随仓库构建的示例。其他应用的实际启动参数、部署库、权限和测试需分别接入。未验证其他平台、安装包或独立 SDK。
