# M55 Linux 验收

状态：唯一独立评审者完成设计、代码与最终实窗验收复核，55.1–55.4在当前Linux范围通过。基线Studio `4ed13fb`、libsimple `cfc056ea`，本阶段分别提交两个仓库。

## 实现与验收结果

- 当前未保存GUI、版本、工作台端点、选区和有效场景组成冻结基线。前后独立worker使用相同profile、字体、翻译、主题和资源字节，真实Vulkan renderer导出，不启动业务脚本、自定义宿主、构建或发布。未覆盖组件明确标注。
- 原生审阅显示前后图、完整源码差异、声明属性与具名路径运行时树差异，重复实例待核对。宽窗并排、900dp窄窗堆叠；独立滚动、主题、焦点、关闭和审批实看通过。窄窗缩略图适合整体比较，细节结合源码/属性差异。worker失败保留静态差异并禁用应用。
- 拒绝及关闭未应用候选零修改。准备期间保留源码焦点，真实输入令旧候选过期，保留新原文。异步迟到结果不能重新启用取消/过期候选。非法新prepare不破坏旧审阅窗口。旧工作台端点及候选id在重开后被拒绝。
- 多文件一次应用草稿，包含未打开的修改目标、仅导入的既有组件、新建可复用GUI。项目树/导入/画布同步。新组件再次审阅后，撤销第二次编辑仍保留创建状态；任一成员原生Ctrl+Z回放整组，新文件逻辑消失但稳定槽位/重做历史保留。IME组合期间不回放。
- 独立本地保存经过两次明确按钮确认；保存期间冻结工作台。复用Plan与Core AtomicFileWriter，新文件expected_absent无覆盖；已有文件最终核对到替换仍有外部写入竞态，不承诺磁盘级多文件原子。任务专用结果文件完整记录逐项发布、持久化和字节核对；部分失败接纳仍匹配的已核对基线，其余保留草稿。
- 工作区恢复包含未打开草稿、新组件及新增导入图，先在独立Index准备后接纳，建立新的恢复批次历史；不恢复旧审批或全部会话历史。保存重开实测Main页签实际可见且GPU画布已映射。最后一次Dock布局恢复显式对齐活动文档，修复了纹理已接收但画布挂在隐藏页签的问题。

正式脚本深色 `build/m55-native-final-14` 与浅色窄窗及私有输入法协议 `build/m55-native-light-9` 完整通过。全部截图只读取明确测试窗口renderer；私有Wayland显示器和虚拟输入隔离，不捕获或控制用户桌面。运行产物不入Git，复跑生成。

主库源码测试38例、19,241条断言通过。Studio定向9/9通过：项目索引、设计命令、工具箱、会话编辑、布局值、源码导航、项目助手、候选发布和原有审阅。发布器实际验证嵌套新文件、无覆盖冲突、已发布新文件保留、回滚及持久化未确认报告。JavaScript语法检查及Python格式检查通过。

旧 `studio_design_x11` 另行复跑未通过：旧坐标流程期待补全Padding，实际选择AnnotatedScrollBar；该夹具使用Xvfb/GL且共享GPU画布不可用。未以此声明完整X11设计器验收，当前阶段主链采用私有Wayland/Vulkan正式用例。源码导航首次旧二进制测试出现bad_alloc，重建目标后复跑通过。

## 复跑

```sh
cmake --build build --target simple-studio simple-studio-preview studio-author studio-source-target -j6
ctest --test-dir build --output-on-failure \
  -R '^studio_(project_index|design_commands|toolbox_alignment|session_edit|layout_values|agent_project|candidate_save|agent_review|source_navigation)$'
PYTHONPATH=tests:../libsimple/tools/automation python3 tests/m55_review_linux.py build build/m55-linux \
  --compositor "$PRIVATE_COMPOSITOR" --controller "$PRIVATE_CONTROLLER" --input-driver "$NATIVE_INPUT_DRIVER"
```

浅色窄窗另用独立输出目录，增加 `--light --narrow --ime-protocol "$INPUT_METHOD_V2_XML"`。主库 `tests/native_gui/ui_source_tests.cpp` 按库测试目标复跑，包含组原子失败、历史边界、弱成员生命周期、prepare/publish与保存基线、IME/保存守卫及accept_saved/check_saved。

实际模型供应商网络、完整输入法软件及其他平台尚未验收；本地完整流程不以模拟模型结果代替网络验收。
