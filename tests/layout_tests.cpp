#include "../src/trace.hpp"
#include <iostream>
using namespace StudioLayout;

int main()
{
    int  failures = 0;
    auto check    = [&](bool ok, const char *message)
    {
        if (!ok)
        {
            std::cerr << message << '\n';
            ++failures;
        }
    };
    InspectionNode node;
    check(!geometry(node).intersection, "unavailable");
    node.has_layout = true;
    node.bounds     = {24, 12, 96, 32};
    node.clip       = {0, 0, 100, 64};
    check(geometry(node).intersection == Rect {24, 12, 76, 32} && geometry(node).summary == "右侧超出 20 dp", "right");
    node.bounds.x = 101;
    check(geometry(node).intersection->width == 0 && geometry(node).summary.contains("相离"), "disjoint");
    node.bounds.x = 100;
    check(geometry(node).summary.contains("边缘"), "touching");
    node.bounds.width = 0;
    check(geometry(node).summary.contains("尺寸为零"), "zero width");
    node.bounds = {-.125f, -1.5f, 100.375f, 67.5f};
    check(geometry(node).intersection == node.clip &&
              geometry(node).summary == "左侧超出 0.125 dp  ·  上侧超出 1.5 dp  ·  右侧超出 0.25 dp  ·  下侧超出 2 dp",
          "fractional");
    node.bounds = node.clip;
    check(geometry(node).summary.contains("无法判断文字是否完整"), "no text measurement");
    node.clip.height = 0;
    check(geometry(node).summary.contains("裁剪框尺寸为零"), "empty clip");
    check(declaration(node.layout)[0].contains("未提供"), "missing declaration");
    auto &l    = node.layout.emplace();
    l.padding  = {1, 2, 3, 4};
    l.column   = 0;
    l.row_span = 3;
    auto rows  = declaration(l);
    check(rows[0] == "自动 × 自动" && rows[1].contains("无上限") && rows[2] == "1   2   3   4" &&
              rows[6].contains("行 自动   列 0") && rows[6].contains("跨 3 行"),
          "layout");
    InspectionTree tree;
    check(parent_label(tree, node) == "根节点", "root");
    node.parent = 1;
    check(parent_label(tree, node).contains("子树外"), "subtree");
    tree.truncated = true;
    check(parent_label(tree, node).contains("截断"), "truncated");
    LayoutTrace trace {.node = 3, .state = LayoutTraceState::Accepted};
    check(trace_summary(trace).contains("没有可用"), "unknown metrics");
    trace.text = LayoutTextMetrics {116, 180, true};
    check(trace_summary(trace).contains("64 dp"), "text width");
    trace.text = LayoutTextMetrics {116, 40, true};
    check(trace_summary(trace).contains("字形被裁剪"), "external clip");
    trace.steps.push_back({3, 1, MeasureStep {{std::numeric_limits<float>::infinity(), 80}}});
    trace.steps.push_back({3, 1, MeasureStep {{144, 80}}});
    auto text = trace_steps(trace);
    check(text.contains("不限") && text.contains("02  #3") && text.contains("144.0"), "ordered measures");
    check(trace_geometry(trace).contains("没有选中节点"), "missing arrangement");
    trace.steps.push_back({
        3, 1, ArrangeStep {.bounds = {0, 0, 144, 40}, .clip = {0, 0, 112, 40}}
    });
    check(trace_steps(trace).contains("最近测量 02"), "last measure before arrangement");
    check(trace_geometry(trace).contains("右侧超出 32 dp"), "viewport clipping");
    trace.steps.push_back({
        3, 1, ArrangeStep {.bounds = {0, 0, 144, 40}, .clip = {0, 0, 144, 40}}
    });
    check(!trace_geometry(trace).contains("超出"), "last arrangement");
    trace.state = LayoutTraceState::Discarded;
    check(trace_summary(trace).contains("未提交"), "discarded");
    return failures ? 1 : 0;
}
