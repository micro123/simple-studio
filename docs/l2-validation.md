# L2 布局检查与交互联调

2026-12-24，Linux X11。Studio 0.1.0 基于 `66a8565`，libsimple 基于 `cbd7190d`，两边配套本轮源码。在 [L1](l1-validation.md) 的单次诊断样本上完成 [L2.1 至 L2.4](native-gui-layout-inspector-plan.md#l2)。

## 如何复查

按 [README](../README.md) 从源码构建。以下命令在 Studio 仓库执行，第二条额外需要 ImageMagick 的 `import`。

```sh
ctest --test-dir build --output-on-failure --repeat until-fail:3
xvfb-run -a -s '-screen 0 1500x1000x24 -dpi 96' \
  python3 -B tests/layout_navigation.py build/simple-studio \
  build/studio-layout-target build/l2-nav
```

| 用例 | 检查结果 |
| --- | --- |
| studio_layout_values | 边界 (24,12,96,32) 与裁剪框 (0,0,100,64) 得到交集 (24,12,76,32)，右侧超出 20 dp。另覆盖分离、贴边、零宽、空裁剪框、无布局、四侧小数差值、未知声明、自动与第 0 列、根与缺失父级 |
| studio_session | 未授权拾取保留树操作。切换到另一窗口不沿用原选中项。断开、取消读取、目标退出与重连均重新建立状态 |
| studio_layout_navigation | 显式授权后拾取 A3，鼠标和快捷键沿两级祖先往返，核对相同快照序号。刷新后保留有效身份。目标 Esc 和 Studio 取消均可继续检查。同名 A3 重建后原选择失效。大树末项不在截断样本内时无替代选择 |
| studio_layout_baseline | 对照进程内样本和端点的 A1 至 A4、宽窄窗口、滚动前后、部分树和载荷。Studio 实际展开 A3View 并选中 A3 |

## 判读和画面

- 在 480 dp 宽目标上，A3 的边界为 (144,319,144,40)，裁剪框和交集为 (144,319,112,40)。界面报告右侧超出 32 dp。查看父级后返回，无新增诊断请求。目标滚动 32 dp 并刷新后，交集覆盖整个按钮。
- A4 的按钮边界在裁剪框内。没有文字测量数据，界面明确提示无法判断文字是否完整。声明文件和行列只指向节点来源。
- Studio 在 96 DPI 深色界面检查初始状态、拾取、选中、父级、换窗、重建、截断与刷新画面。850 × 550 最小窗口下，左右区域和状态栏有独立空间。F6 切换焦点，End 可滚到声明位置和快照信息。详情滚动条独占区域。
- 修复框架 TreeView 的默认行内容偏上。36 dp 行的文字和箭头随行中心下移 4 dp。框架 44 dp 回归在修复前测得正文高 28 dp、图标中心 102 dp、行中心 110 dp。修复后正文填满行高，图标与行中心重合。框架独立分页树在 96 和 192 DPI 复查浅色、深色、展开、折叠、滚动和失败恢复。

## 框架与范围

Studio 使用公开的 `InspectionClient::pick`。原先只有 DevTools 能执行拾取，现双方共用框架内部的启动、轮询和取消流程。Studio 按需调用，拒绝授权时不升级权限。拾取成功后按连接、窗口、场景及挂载节点匹配新样本。祖先导航只读当前样本，更换样本清空返回路径。

框架侧用 GCC 和 Clang 检查公开头，运行公开头布局、自动化、客户端、端点、来源、Inspector、诊断和运行时 UI 共 8 项测试。分页树示例复查命令在 libsimple 仓库执行，构建目录需包含 `libsimple_native_gui_data_views`。

```sh
for dpi in 96 192; do
  python3 -B tests/native_gui/tree_views_probe.py build-retire/full \
    "build-retire/full/l2-tree-$dpi" --dpi "$dpi"
done
```

以上为源码构建和私有 Xvfb 窗口联调。Studio 的主题与 DPI 组合、真实业务应用、完整 B1 至 B6 和成本复核留给 L3。安装态与独立 SDK 消费验证后置。
