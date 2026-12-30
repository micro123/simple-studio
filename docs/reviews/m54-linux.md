# M54 Linux 验收

状态：实现、深色完整流程及浅色900dp窄窗验证通过，唯一独立评审者最终确认通过。

## 交付范围

“视图 → 场景画板”（Ctrl+Alt+S）在设计工作台打开1至4个静态画板，宽窗两列、窄窗一列。每板可配置名称、逻辑尺寸、1/1.5/2倍模拟像素比例、主题、语言与样例数据；使用原生表单和带留白的主题编辑器。画板配置存入工作区，基线只保留在本次会话。默认语言从当前项目派生。

同一批草稿、导入、字体和资源只冻结一次。候选审阅与画板共用内部 `preview_snapshot` 管线，画板使用当前账户私有运行目录及每场景受限sidecar，不改项目profile，不启动业务宿主。普通刷新捕获全部当前草稿；单板刷新仅在启动前重新核实原批次源码、配置和依赖后复用冻结树。关闭面板、新批次和关闭项目取消旧任务并收尾worker。

每板PNG与控件树核对同一成功截图帧，带实际后端、逻辑/像素尺寸、源码摘要及M53布局证据。问题列表沿父链定位Grid轨道或尺寸约束，按实际属性文件、摘要、行列及token检查后跳转。选区只标记唯一声明；重复模板不猜实例，图片点击核对可见裁剪及批次身份。失败板保留同key上一成功图并明确标旧，禁用定位和比较；没有历史则清空卡片。配置损坏标旧，恢复原有效内容后自动重建。

基线的可比条件与GUI源码身份分离。同条件才比较像素及唯一声明配对的结构/问题，配置、资源、字体、实际后端或像素条件改变标不可比；两侧歧义集合合并排除，同类问题保留多条，部分证据明确提示未知。基线显式限64MiB像素和16MiB元数据，不持久保存像素。

## 验证与复跑

```sh
cmake --build build --target simple-studio simple-studio-preview studio-artboard-tests
ctest --test-dir build --output-on-failure \
  -R '^studio_(design_commands|layout_analysis|layout_values|project_index|candidate_save|session_edit|artboard_settings)$'
PYTHONPATH=tests:../libsimple/tools/automation python3 tests/m54_artboards_linux.py \
  build build/m54-final-dark --compositor "$PRIVATE_COMPOSITOR" \
  --controller "$PRIVATE_CONTROLLER" --input-driver "$NATIVE_INPUT_DRIVER" \
  --ime-protocol "$INPUT_METHOD_V2_XML"
```

浅色窄窗改输出为 `build/m54-final-light`，增加 `--light --narrow`。测试启动显式私有Wayland合成器，只向虚拟输出注入输入，只捕获测试窗口renderer，不读取用户桌面。日志、JSON、PNG均为忽略的可复跑产物，不随文档交付。

7项CTest通过。正式脚本覆盖：固定列截断报告精确选中 `ColumnSpec`；未保存改列480dp使基线像素变化，磁盘未改；撤销后同条件差归零；非法profile恢复相同内容；中文输入法预编辑与提交；单板坏模型不影响其他板并保留旧图；单板刷新、比例配置、增删；保存重开工作区恢复场景而不恢复旧基线；刷新后关闭取消。

脚本另在同一私有环境调用C++核心模式，GPU及软件后端各验证真正空重复列表/两条实例、2倍实际像素、中英资源长译文的M53截断证据、导入文件摘要、非法场景对象/坏模型隔离、同冻结树单板刷新、产物清理和取消。M55共用冻结/导出管线回归已通过，仍保留拒绝、未保存多文件、整组撤销重做及显式保存边界。

最终日志为 `build/m54-build-final.log`、`build/m54-units-final.log`、`build/m54-final-dark.log`、`build/m54-final-light.log`；各UI目录内 `render-core.log` 为真实GPU/软件场景结果。M55回归在 `build/m54-m55-regression.log`。独立评审包含实际窗口图的配色、表单留白、滚动裁切、基线变化/撤销、失败旧帧和配置恢复。

## 边界

本阶段验收Linux。模拟像素比例不代替物理高DPI显示器验收；其他平台未实测。画板为隔离静态设计，不宣称项目专属业务宿主可运行；原生业务联调仍属于M59。软件静态截图按自身实际成功帧配对，不改变M53实时软件画布的精确诊断限制。未知/预算省略及重复模板继续只读说明。

已知非阻断显示限制：控件大于窄画板时，选区边框按完整控件bounds绘制，可能伸出图片边界；文字保留完整尺寸，点击仍按实际可见裁剪核对。

按用户要求，在M54验收、提交与推送后暂停总目标，不开始M56–M60；已经按依赖顺序完成的M55不回退。
