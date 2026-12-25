# S9 资源与译文

Windows 安装版默认使用随包提供的 `simple-i18n.exe`。需要指定其他编译器时，在启动 Studio 前将 `STUDIO_I18N` 指向受信任的可执行文件。打开 `examples/properties/Main.gui`。通过视图菜单的「资源与译文」或 Ctrl+R 搜索名称、资源值、原文或已编译译文。用方向键和 Enter 选取，也可直接点击。工作台跳转到第一处声明中的调用，在属性面板列出同项引用。资源值可通过已有配置编辑流程保存。缺少配置或定义时保留对应源位置和诊断。

翻译仍在原有翻译工作台或 PO 文件中维护。使用运行菜单的「编译翻译」或 Ctrl+F10，由 Studio 在后台执行严格编译。预览配置需包含项目内的 `translation_project`、`definitions` 和主语言 `language`。编译器要求新目录，工作台先在临时目录生成，再用 Core 按基础清单验证，并原子发布主语言目录到项目内的 `build-studio-i18n/<入口名>.catalog.json`。嵌套入口保留相对目录。失败时保留上一次结果和编译器诊断。显式指定 `catalog` 的项目继续使用固定目录，需要先移除该字段才能切换到编译流程。

编译成功后按 F7 重启中文预览，按 F10 检查英文原文回退。已打开的预览不自动替换。修改原文需要先用现有提取工具更新清单。单次搜索按当前可达文件的调用生成，最多列出 4096 项，不枚举未使用资源。

## Windows 验收

基线为 Studio `f86b5e9` 和 libsimple `3b423e42`，Windows x64 MSVC Release、150% 缩放。在临时项目内把「监听」改为「实时监听」，用译文搜索定位 Monitor 的原始调用，复核资源面板焦点、方向键、键入筛选和鼠标操作。实际查看中文 520 × 300 与英文 360 × 288 dp 画面，中文标题已更新，英文标题仍为 Monitor，其他文字和操作区无重叠。重编前后英文画面逐像素相同。删除电平消息的参数占位符后严格编译失败，原目录字节未变。移除 accent 配置后仍能从搜索进入源引用并显示缺失键。另复跑 S4 构建回归和深浅主题属性脚本。

```powershell
cmake --build build-s1 --target simple-studio studio-project-tests studio-layout-tests
ctest --test-dir build-s1 --output-on-failure
python -B tests/project_resources_win32.py build-s1/simple-studio.exe -
```

参数 `-` 使用 Studio 同目录的编译器，也可以换成编译器路径。测试依赖 pywin32 和 Pillow，可选末尾参数为已存在的截图目录。
