# M15 脚本简化与 Windows x64 验收

Studio 基于 ccd4db7 加本次 M15 变更，配套 libsimple ba81b7a8。Windows x64、MSVC Release、
CPython 3.14、软件渲染。本机验收覆盖源码构建、离屏交互、实窗、安装 SDK、搬移及独立启动。
早期原型检查已由共享脚本源、真实插件和安装版回归补充。与设计基线仍有差异，见末节。

## M11 后端与计数器实测

使用 libsimple 的 bb143d92 和本次计数器变更，在 Windows x64 Release 下构建并运行。构建树采用源码联编配置，PATH 需要包含匹配插件的 Python 运行库，测试驱动需要 pywin32 与 Pillow。

~~~powershell
cmake --build build-m6 --target studio-script-examples libsimple_script_tool
python -B tests/models_win32.py build-m6
ctest --test-dir build-m6 --output-on-failure
~~~

- 独立评审指出无参定时回调、动作返回值、Lua 模块隔离及普通宿主验证缺口。已修改回调适配、签名生成和 Lua 模块环境。双模块回归见下一节。
- 两个脚本均由应用宿主加载，定时器发布 Timer ready，两次鼠标点击和一次空格键激活后计数依次为 1、2、3。
- 实看两份窗口截图，数字清晰，按钮标题居中，计时器与宿主状态分开显示。修正初版两行 Ready 难以区分的问题，复验无裁切或遮挡。画面仅覆盖当前亮色计数器。
- CTest 5/5。新建项目不再复制 Python 工具原型。两种模板都能静态插入动作并撤销。
- 无 GUI 命令行宿主分别加载 Python 和 Lua 服务模型，调用 add(7) 得到 10，错误类型被拒绝。旧描述符样例另行复测通过。

## M11 公共模型与 M12 实测

libsimple 的 77f83af3 和 Studio 的 2aa4054 增加公共 ScriptModel、ScriptModelContext 和同上下文双模块测试。
两个后端都验证了 setter 隔离、错误类型拒绝、订阅、写回、调用、停止与第二实例继续运行。

libsimple 的 01d91226 支持直接读字段和调用动作、TextBox 文本写回、批量快照及可观察列表。
工具测试与插件使用同一份 Python 源码。Windows x64 Release 复跑命令如下。

~~~powershell
cmake --build build-m6 --target studio-script-models libsimple_script_tool
ctest --test-dir build-m6 --output-on-failure
python -B tests/books_model_win32.py build-m6
~~~

CTest 7/7。账本输入框连续键入三位数字，保存为 -1234，重开后查询 SQLite 验证值。
检查浅色编辑窗、明暗主窗和深色确认窗，插入点、负数、按钮文字和行对齐正常。关闭确认窗后数据库不变。
列表复用稳定键对应的未变行，脚本与宿主之间仍按数组快照传输，未实现跨语言差量传输。

## 无窗口回归

~~~powershell
cmake --build build-m6 --target studio-offscreen-models
ctest --test-dir build-m6 -R studio_offscreen --output-on-failure
~~~

直接挂载实际 GUI 文档、脚本插件与 ScriptPresentation。在 96、144、192 DPI 分别验证 Lua 和 Python 计数器定时器、鼠标点击、空格键和文本刷新。
账本在独立临时数据目录下测试主题切换、编辑焦点、键盘定位、文本写回、保存、删除确认和恢复两条初始记录。
已检查三档渲染结果，输入框插入点、金额、按钮标题与行间距正常，未见遮挡或裁切。截图复跑生成于 build-m6/offscreen。
测试中由离屏宿主按业务状态切换页面，无法覆盖原生窗口层级、系统对话框和物理屏幕缩放。CTest 全部 10 项通过。

## M13 异步服务

配套 libsimple c15ec104。复跑 tests/books_model_win32.py 与 tests/service_win32.py，参数均为 build-m6。
Windows 系统选择器打开、保存、两种取消、中文路径及导入 3 条均通过。波形的 C++ 采样、暂停恢复、
两种语言调用原生 increment 和 Python 溢出失败诊断通过。单元测试验证等待取消及迟到句柄释放。
桌面动作等待预算为 300 秒。取消等待不证明原生工作已经停止，关闭期间的系统对话框由 M15 实窗专项覆盖。

## M14 三文件工程

在项目中心选择 Python 或 Lua 空白模板，或运行 `python -B tools/studio_project.py new build-m6/demo python blank --apply`。
生成 Main.gui、app.json 和 model.py 或 model.lua。单窗口保留宿主标准入口，默认 Release。
check、run、design、preview 和发布共用推导的资源清单。design 与 preview 启动时生成临时预览配置，
退出时保留用户改过的配置。静态分析覆盖模板的标量字面量和公开动作，Lua 仅支持模板声明语法。
复杂项目可通过 migrate 写出显式配置。仪表盘、设置、原生及混合模板沿用完整配置。

设 STUDIO_BUILD 为构建目录。运行 `python -B tests/minimal_project_tests.py` 验证双语言事件定位、撤销、
含报错语句的静态分析及预览入口参数。CTest 10/10，包含两种模板的真实启动和迁移。安装版发布另验。

## M15 安装与发布

在配置好的 MSVC x64 开发终端按 [M8](m8-windows.md) 准备解释器和 modules。使用空输出目录，
将 STUDIO_PYTHON_HOME 设为与插件匹配的解释器目录。驱动实窗测试的 Python 需要 pywin32 与 Pillow。

~~~powershell
$env:PYTHONUTF8 = '1'
$env:STUDIO_BUILD = (Resolve-Path build-m6).Path
$studio = 'build-m6/Studio-M15'
$sdk = 'build-m6/sdk-final15'
cmake --build build-m6 --target _deps/libsimple/all simple-studio studio-script-examples studio-author studio-frame-target studio-source-target studio-level-preview studio-script-models studio-offscreen-models
cmake --install build-m6/_deps/libsimple --prefix $sdk
$env:STUDIO_SDK = (Resolve-Path "$sdk/lib/cmake/libsimple").Path
& "$env:STUDIO_PYTHON_HOME/python.exe" -B tools/portable.py build-m6 $studio build-m6/modules
python -B tests/installed_win32.py "$studio.zip" $sdk build-m6/studio-frame-target.exe build-m6/accept-final15
python -B tests/relocated_win32.py "$studio.zip"
python -B tests/books_model_win32.py "$studio/bin"
python -B tests/release_panel_win32.py "$studio/bin" build-m6/samples-final15
python -B tools/windows_delivery.py build-m6 "$studio.zip" $sdk build-m6/delivery-final15 --samples build-m6/samples-final15
& ./build-m6/delivery-final15/clean_windows.ps1 -Output 'build-m6/隔离 终验15'
~~~

- CTest 11/11。安装包校验、缺 DLL 诊断、两种主题的工作区与设计器、属性、翻译、帧检查、外部候选构建及结果回归通过。
- 在中文空格目录解压，限制 PATH，使用随包解释器创建两个三文件工程、生成动作、预览。入口写入执行标记的语句未运行。另测 Lua 仪表盘编辑、预览、点击两次和工作区重开。
- 项目中心迁移至 Model，普通动作使用脚本简写。样式和初始状态仍通过资源读取，直接在样式中使用脚本字段会导致加载失败。
- 项目中心发布 Lua 和 Python 三文件计数器、原生仪表盘、混合波形及 SQLite 账本。五包各两轮实窗回归通过。检查发布取消后旧包保留、部署、计数到 2、32 根波形柱、暂停恢复、保存重开、取消与中文 CSV 导出导入。七个压缩包通过交付检查，五个应用在受限 PATH 下独立启动并正常退出。
- 关闭主窗时曾出现原生选择器残留。修复后安装版在选择器可见时关闭主窗，5 秒内正常退出，对话框消失，日志只有一次文件完成回调。平台测试验证重复取消被拒、原生结束前同窗不能重新选择、完成只发一次。
- 实看项目中心明暗主题、Tab 焦点、发布报告、按钮状态、计数器、仪表盘、波形、账本列表与编辑窗。标题清晰，按钮文字居中，读数和行间距正常，未见遮挡。鼠标命中和键盘编辑结合前述实窗和离屏回归检查。此次未单独验证超长列表滚动。输出、日志和截图只保留在构建目录。

## 普通程序复用脚本

随包 examples/counter/host.cpp 只链接 script 和 runtime。用安装 SDK 独立编译，运行时指定插件目录，
工作目录放置 counter.py 和 counter.lua。宿主创建同一上下文内的两个模型，写入 41、订阅、调用 increment、
等待动作完成、读取结果，再停止第一个模型并确认第二个仍可调用。两种语言均输出 first=42, second=0。

~~~powershell
$bin = (Resolve-Path "$studio/bin").Path
$hostBuild = "$env:STUDIO_BUILD/model-host-final"
cmake -S tests/fixtures/model-host -B $hostBuild -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl "-DCOUNTER_DIR=$bin/examples/counter" "-Dlibsimple_DIR=$env:STUDIO_SDK"
cmake --build $hostBuild
$env:PATH = "$bin;$env:PATH"
Push-Location "$bin/examples/counter"
& "$hostBuild/model-host.exe" $bin lua
& "$hostBuild/model-host.exe" $bin python
Pop-Location
~~~

## 验收边界

脚本集合仍发送整数组快照。桌面窗口与偏好使用已有字段约定，文件异步接口的实窗覆盖为 Python。
普通服务取消等待后可释放迟到句柄，不保证底层原生操作已停止。静态预览仅覆盖模板语法。
未在全新系统、100% 或 200% 物理桌面和其他操作系统复验。三档离屏结果只证明对应渲染与交互。
