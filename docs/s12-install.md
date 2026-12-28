# S12 独立 SDK、安装和 Windows 分发

## 使用安装包

将 ZIP 解压到新目录，保留 bin 和 share 的相对位置。从安装根目录执行下面的命令。直接启动会打开控件检查器，传入项目与入口打开工作台。只加载可信的工作区、项目和构建候选。

```powershell
./bin/simple-studio.exe --help
./bin/simple-studio.exe --project "$env:GUI_ROOT" --entry Main.gui
```

bin 下有工作台、默认预览宿主、翻译编译器、工作台界面与图标及所需 DLL。可用脚本后端部署到 bin/libsimple/plugins；检测到 Python 开发环境时同时原样部署标准库和扩展，独立 SDK 环境需提供匹配的 Python 运行环境。预览不需要启动目标应用。翻译默认使用同目录的 simple-i18n，显式设置 STUDIO_I18N 时按指定程序启动。自定义预览宿主和业务应用使用各自的运行库。

需要构建候选时，从配置好该项目编译器、构建工具和 SDK 的终端启动 Studio。将 [项目接入](project-integration.md) 中的 STUDIO_SOURCE_DIR 设为安装目录内的 share/simple-studio，即可使用随包提供的 StudioCandidate.cmake 和回放模板。候选文件由目标项目生成，不随安装包分发。直接运行导出的 Python 用例另需对应 SDK 的自动化模块。

## 独立构建

使用 Windows x64 MSVC 开发终端、CMake 3.24 以上和 Ninja。准备支持 C++23 的编译器、已安装的同架构共享 SDK、OpenSSL 和 nlohmann_json 3.12 以上。SDK 要启用 NativeGui、native_gui_script、ICU、image 和 Crypto，带有 simple-i18n 工具、运行依赖及许可目录。根据本机依赖布局设置 CMAKE_PREFIX_PATH、OPENSSL_ROOT_DIR、nlohmann_json_DIR 等包查找变量。

下面的 SDK 步骤供需要重新生成 SDK 的开发者使用。已安装 SDK 时跳过这一步。按框架的构建要求配置 libclang、图形、字体及图片依赖。主机开发环境通过环境变量给出目录。

```powershell
cmake -S "$env:LIBSIMPLE_SOURCE" -B build-s12-sdk -G Ninja `
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl `
  -DLIBSIMPLE_BUILD_EXAMPLES=OFF -DLIBSIMPLE_BUILD_TESTS=OFF `
  -DLIBSIMPLE_BUILD_EXTRAS=OFF -DLIBSIMPLE_BUILD_SCRIPT_LUA=OFF `
  -DLIBSIMPLE_IMAGE_WEBP=OFF -DLIBSIMPLE_IMAGE_GIF=OFF `
  -DLIBSIMPLE_BUILD_NATIVE_GUI=ON -DLIBSIMPLE_BUILD_NATIVE_GUI_SCRIPT=ON -DLIBSIMPLE_PLATFORM_ENABLE_ICU=ON `
  -DLIBSIMPLE_BUILD_CRYPTO=ON "-DCMAKE_INSTALL_PREFIX=$PWD/build-s12-prefix"
cmake --build build-s12-sdk --target install --parallel 5
$env:LIBSIMPLE_SDK = "$PWD/build-s12-prefix"
```

在 Studio 根目录用全新构建目录配置。将 STUDIO_LIBSIMPLE_SOURCE_DIR 置空可明确选择已安装 SDK，即使旁边有框架源码。源码联编仍可使用 [README](../README.md) 中的命令。若 SDK 的外部 DLL 分散在其他目录，配置时通过 STUDIO_RUNTIME_DIRS 传入目录列表。

```powershell
cmake -S . -B build-s12 -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DSTUDIO_LIBSIMPLE_SOURCE_DIR= `
  "-Dlibsimple_DIR=$env:LIBSIMPLE_SDK/lib/cmake/libsimple" `
  "-DCMAKE_INSTALL_PREFIX=$PWD/build-s12-app"
cmake --build build-s12 --target install --parallel 4
ctest --test-dir build-s12 --output-on-failure
cmake --build build-s12 --target package
```

Windows 的 SDK 构建通过 CPack 生成 ZIP 和 SHA256 文件。源码联编支持本地安装。两种构建使用 SDK 的 libsimple_deploy_runtime 部署构建目录。安装时以三个程序为入口重新扫描运行时依赖，排除系统组件，拒绝从暂存目录外补齐缺失 DLL。安装目录不复制测试目标和整个 SDK。下列检查在带有 CMake 和二进制依赖检查工具的开发终端运行。

```powershell
cmake "-Dstudio_bin=$PWD/build-s12-app/bin" -Dstudio_i18n=1 `
  -P build-s12-app/share/simple-studio/cmake/InstallRuntime.cmake
python -B tests/installed_win32.py build-s12/simple-studio-0.1.0-win64.zip `
  "$env:LIBSIMPLE_SDK" build-s12/studio-frame-target.exe build-s12/acceptance
```

## 本轮验收

Studio `5c0dbe4` 加本阶段变更，libsimple `3b423e42`，Windows x64，MSVC Release、Ninja、150% 缩放，Python 使用 pywin32 和 Pillow。验证脚本在交互桌面运行，日志与截图按上述输出目录复跑生成。

- 框架独立构建和安装。Studio 通过 find_package 导入 SDK，未在该构建目录联编框架。独立构建与源码联编均通过安装和两项 CTest。
- ZIP 内有三个程序和 27 个运行 DLL，另含 UI、项目接入脚本及 SDK 许可文件。核对校验文件和依赖后，复制一份缺少 native_gui.dll 的目录，检查按预期失败。
- 解压目录含中文和空格，从另一个空目录启动。将 PATH 限定为系统目录并移除 STUDIO_I18N，复跑工作区恢复、补全与类型诊断、静态画布、属性、翻译编译、双语预览和输入与慢帧关联。
- 使用随包提供的项目接入脚本与独立 SDK 配置新的外部候选，初始无可执行程序。由工作台在开发终端环境首次构建并部署，核对目标 DLL 与 SDK 内容相同。复验语义失败、定位、修正、八组视觉差异及基线保护。工作目录始终为空。
- 将安装目录内的工作台与 simple-music `8a7c3f5` 的独立工具链配合，按 [S5](s5-integration.md) 的两组 Windows 脚本复验设置页、音效页、拾取与源码定位、隔离音量写入、重开读回、故意失败与恢复。使用静音测试进程。
- 实窗复核深浅主题、窗口缩放、焦点与键盘操作、菜单和按钮命中、滚动、诊断行与差异图、图标加载和中英文预览。未发现安装路径导致的资源缺失。

测试在当前 Windows 开发机的干净目录进行。系统字体、系统组件及已安装的 MSVC 运行库仍可用。未覆盖全新操作系统、其他架构、其他平台、代码签名、在线更新或公开分发。ZIP 为本地构建产物，不纳入 Git。
