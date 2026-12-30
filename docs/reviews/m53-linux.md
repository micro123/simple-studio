# M53 Linux 验收

状态：当前 Linux 实现、功能及 UI/UX 验收通过，唯一独立评审者最终复核通过。

## 范围与证据

主库提供成功帧被动布局证据与 `analyze_layout`，Studio 提供可滚动盒模型、局部边编辑、父链及约束属性定位。数值来自实际 measure/arrange/draw，不新增业务 getter 或正文采集。四边正式顺序 L/T/R/B，最后实际编辑的边驱动逐边/水平/垂直/全部联动，非目标边沿用同帧值；Gap 独立提交。相同数值保留原文与历史。

当前 DSL 的 Padding/Margin/Gap 为 DirectProperty，不具有可复用的样式胜出追踪。面板仅编辑核实过的唯一类型化本地字面量，绑定及未知/程序来源只读，重置删除本地值恢复控件默认布局；不改写共享样式。附加 Grid/Canvas 样式约束仍可读和定位。

FRAME、纹理 submitted、源码版本、选区和实际挂载联合校验；操作时即时重验，异步校验关联唯一预览快照目录与请求号，旧会话不接纳。首帧等待、运行态和输入法活动不能提交。GPU 画布支持精确配对；软件回退继续普通预览，面板明确提示暂不支持精确诊断，不能冒用异步截图的当前窗口计数。

内部缓存最多4096个测量节点/4MiB，每节点32段无正文文字；复制诊断证据有独立512KiB及基础预算剩余额度，worker JSON证据另限512KiB，省略显式partial。分析256问题/4096兄弟比较，缺证据不能推断没有问题。可见兄弟几何交叠仅提示待核对；单一支持Scroll区分可滚入、仅部分显示及范围无交集，中间裁剪/嵌套/FreePan未知。

## 复跑

```sh
cmake --build build --target simple-studio simple-studio-preview studio-design-tests studio-layout-analysis-tests
ctest --test-dir build -R '^studio_(design_commands|layout_analysis|layout_values|project_index|candidate_save|session_edit)$' --output-on-failure
PYTHONPATH=tests:../libsimple/tools/automation python3 tests/m53_layout_linux.py build build/m53-private \
  --compositor "$PRIVATE_COMPOSITOR" --controller "$PRIVATE_CONTROLLER" --input-driver "$NATIVE_INPUT_DRIVER"
```

浅色窄窗增加 `--light --narrow --ime-protocol "$INPUT_METHOD_V2_XML"`。测试显式私有Wayland/GPU，虚拟输入只对HEADLESS测试输出，截图只取连接测试窗口renderer。未读取或截取用户桌面。生成日志/PNG忽略且不入库，需复跑生成。

主库 `native_gui_diagnostics_tests` 包含新 `[layout-evidence]` 用例；以仓库 `tests/platform_tests/x11_test_display.py` 在隔离X11显示运行。已有全部诊断用例通过11例564断言；新用例38断言覆盖固定Grid实际轨道、长Button、纯重绘成功帧及历史快照不变、不读Spy语义、轨道修改后文字溢出消除。Studio相关6项CTest通过。

私有Wayland正式脚本已在深色和浅色900dp窄窗+真实输入法协议完成：固定96dp父列限制无Width/MinWidth/MaxWidth的nowrap按钮，从按钮报告直接跳到ColumnSpec精确源码选区，改为480dp后诊断消失，Ctrl+Z恢复；内边距修改及撤销、非法负值零写入、IME活动禁用、保存并重开恢复右边数值；真实滚动内容验证可滚入/部分/禁用轴无交集。用户指出配色与ComboBox贴边后，面板已补明确padding和Studio主题编辑器，最终深浅主题及 ComboBox 展开画面已实看复验通过。

## 边界

本轮只验Linux。软件画布精确诊断、其他平台、未知控件绘制规则及业务遮挡/操作可达性没有完成声明。输入控件文字不参与正文截断诊断。DPI模拟和物理桌面实测不混记。

最终格式化后深色 `build/m53-native-final.log`、浅色900dp及IME `build/m53-native-light-final.log` 均通过，画面位于对应 `build/m53-private-final` 和 `build/m53-private-light-final`，只作可复跑本机产物。唯一独立评审者复核代码、日志、盒模型、下拉弹层及精确源码选区后通过。
