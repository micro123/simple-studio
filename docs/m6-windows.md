# M6 应用发布与部署（Windows x64）

S24 首版使用 [发布工具](../tools/studio_release.py)、[发布配置](../examples/windows-x64.json) 和 [S23 回归计划](../tests/release.json)。输入是 [M4 工程](m4-validation.md) 的 `studio.json`、`app.json` 和 `assets.json`。输出为可解压的应用 ZIP。用户解压后双击 `start.cmd`，无需启动 Studio。

## 准备

在交互式 Windows x64 桌面打开 Visual Studio x64 开发者 PowerShell，工作目录为仓库根。沿用 [源码构建](../README.md#从源码构建) 的依赖路径及 `STUDIO_RUNTIME_DIRS`，保留相邻的 libsimple 源码和 MSVC 可再发行运行库。发布工具使用 Python 3.12 以上、pefile 和 pywin32，实窗截图另需 Pillow。将 `STUDIO_PYTHON_HOME` 指向含有开发库的 x64 CPython 3.12～3.14 安装根目录，必须与脚本插件的编译版本一致。命令行工具和应用内嵌 Python 可用不同版本。

```powershell
$env:PYTHONUTF8 = '1'
$env:STUDIO_BUILD = Join-Path $PWD 'build-m6'
cmake -S . -B build-m6 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl -DCMAKE_C_COMPILER=cl `
  -DLIBSIMPLE_BUILD_SCRIPT_LUA=ON -DLIBSIMPLE_BUILD_SCRIPT_PYTHON=ON `
  "-DPython3_ROOT_DIR=$env:STUDIO_PYTHON_HOME" "-DPython3_EXECUTABLE=$env:STUDIO_PYTHON_HOME/python.exe"
cmake --build build-m6 --target simple-studio studio-script-examples libsimple_assetpack studio-project-tests studio-design-tests studio-layout-tests
ctest --test-dir build-m6 --output-on-failure
```

`simple-studio` 构建时通过 SDK 部署运行库。发布工具从该目录、宿主目录、应用输出和 MSVC 运行库中按 PE 导入表递归收集实际依赖，检查 x64 架构。仅在可信项目、发布包和测试计划上运行。构建会执行项目代码，导入检查会加载模块，回归计划可以启动命令。文件哈希用于核对内容，不能证明发布者身份。

## 打包与部署

每次选择新的输出目录。下面的命令创建四个 dashboard 工程，并打包已有的多窗口账本。示例将版本设为 `1.0.0`，实际发布时应为每个构建指定可区分的版本。

```powershell
foreach ($kind in 'native','lua','python','mixed','books') {
    $project = "build-m6/demo-$kind"
    if ($kind -eq 'books') {
        $project = 'examples/books'
    } else {
        python -B tools/studio_project.py new $project $kind dashboard --apply
        if ($LASTEXITCODE) { throw "创建失败 $kind" }
    }
    $package = "build-m6/package-$kind"
    python -B tools/studio_release.py pack $project examples/windows-x64.json --out $package
    if ($LASTEXITCODE) { throw "打包失败 $kind" }
    $observe = @()
    if ($kind -ne 'native') { $observe = @('--observe', 'count,stats,action,summary') }
    python -B tools/studio_release.py deploy "$package/application.zip" --version 1.0.0 `
        --out "build-m6/部署 $kind" --restart --plan tests/release.json @observe
    if ($LASTEXITCODE) { throw "部署或验证失败 $kind" }
}
python -B tests/release_errors.py build-m6/package-lua/application.zip
```

- 配置的 `target` 为 `windows-x64`。工程必须选择 Release。可用 `runtime` 数组补充 DLL 搜索目录，支持环境变量，相对目录按调用目录解析。
- 原生应用按资源映射复制页面。脚本应用只带选定语言插件，以 `simple-assetpack` 构建 `application.assets`，由 `simple-app-host` 加载。混合工程使用脚手架的 `studio.counter.math-1.0.0.lsplugin`，构建产物进入资源包，依赖 DLL 放在宿主旁。模块身份和版本还由宿主加载时核对。
- Python 包含解释器、标准库、DLL 和原生扩展，排除测试、缓存、Tk、IDLE 和开发机的 site-packages。用相对导入引用项目模块，例如账本的 `from .rules import validated, totals`。将 `rules.py` 登记在 `assets.json` 中。发布工具从入口沿相对导入检查已打包的源码，缺少模块时在构建阶段报错。项目代码由应用宿主加载。
- 第三方包预先安装到独立的项目子目录，配置 `packages` 指向该目录。随包解释器隔离检查入口及所引用项目模块中的外部导入，包括可选导入。动态加载的外部模块请在 `imports` 数组中显式列出。运行时动态加载的额外文件仍需项目自行声明、验证。
- `deploy` 在本机新目录解压，检查版本、架构和文件摘要，限制子进程 PATH，隔离用户资料，按进程查找窗口并核对实际执行文件。回归命令通过 `STUDIO_PID` 和 `STUDIO_DEPLOY` 连接该实例。示例计划只适用于以上五个工程，其他项目替换为自己的 S23 计划。省略计划只检查启动、短时存活和退出。`--restart` 关闭后使用同一数据目录再运行一次。
- 查看 `status.json` 的 `stage` 区分构建、传输或解压、版本校验、启动及回归失败。每轮的 `run-N/startup.log` 保留宿主输出，`run-N/results` 包含 JUnit、HTML、用例日志和截图。日志可能含业务内容，不直接对外共享。

## 验收记录

基于 Studio `de34d65` 后的工作树和 libsimple `eb0ab071`。Windows x64，MSVC Release，CPython 3.14，软件渲染，150% 缩放。已运行上述五类工程的构建、打包、中文及空格目录部署、关闭和重启。Studio CTest 3/3 通过。五包两轮共 10 次 S23 用例通过。另以受限 PATH 和无效的外部 Python 路径运行每个解压目录的 `start.cmd`，均显示窗口并正常退出。

| 应用          | 实测结果                                                                     |
| ------------- | ---------------------------------------------------------------------------- |
| 原生 C++      | 独立程序加载 Dashboard，重启后窗口和页面可见                                 |
| Lua 和 Python | 分别点击两次 Increment，观察值从 0 到 1 再到 2                               |
| Python 账本   | 打开编辑子窗口并保存新记录，支出变为 79，重启后 SQLite 中同一记录仅一条      |
| Lua 和 C++    | 页面显示帧序号、峰值及均值，暂停、恢复有效，两次启动均从截图检出 32 根波形柱 |

实际查看了五个主窗口和账本编辑窗口。标题、按钮和数值可读，波形、中文记录及操作区可见，编辑窗口可接收鼠标并保存。此次增加的是命令行发布流程，未新增工作台面板。测试还核对了 Python 进程加载的解释器 DLL 和原生扩展位置。失败用例覆盖丢失 ZIP、版本错误、资源损坏、无效启动参数、用例主动失败、错误架构、缺少 Python 导入和缺少页面。

本轮只验收本机 Windows x64。开发机仍装有编译器、SDK 和解释器，未在全新系统上复验。未覆盖远程传输、Linux、ARM64、代码签名或公开分发审查。
