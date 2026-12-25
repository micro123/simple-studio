#include "../src/trace.hpp"
#include "../src/input.hpp"
#include "../src/frame.hpp"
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
    trace.runs = {
        {116, 180, true}
    };
    check(trace_summary(trace).contains("64 dp"), "text width");
    trace.runs = {
        {100, 30,  false},
        {116, 180, true }
    };
    check(trace_summary(trace).contains("第 2 段"), "only second run overflows");
    trace.runs = {
        {116, 40, true}
    };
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
    using K = InputEvent::Kind;
    InputTraceSnapshot input {.session = 2};
    check(input_report(input, tree, 3, input_routes(input)).summary.contains("没有记录"), "no delivery");
    input.records = {
        {.sequence = 1, .target = 3, .receiver = 3, .route = 1, .kind = K::Wheel, .consumed = true},
        {.sequence = 2, .target = 3, .receiver = 3, .route = 2, .kind = K::Wheel},
        {.sequence = 3, .target = 9, .receiver = 9, .route = 3, .kind = K::Focus},
        {.sequence = 4, .target = 3, .receiver = 1, .route = 2, .kind = K::Wheel, .consumed = true}
    };
    auto routes = input_routes(input);
    check(routes.size() == 3 && routes.back().size() == 2 && routes.back()[0]->sequence == 2 &&
              routes.back()[1]->sequence == 4 && routes.front().front()->kind == K::Focus,
          "group nested deliveries in entry order, latest operation first in reverse view");
    auto report = input_report(input, tree, 3, input_routes(input));
    check(report.initial == 1 && report.summary.contains("#1 接手") && report.note.contains("3 / 3"),
          "nested route and repeated wheels");
    input.records.erase(input.records.begin(), input.records.begin() + 2);
    input.dropped = 2;
    report        = input_report(input, tree, 3, input_routes(input));
    check(report.title.contains("不完整") && report.routes.contains("起始缺失"), "trace gap");
    input.records.push_back(
        {.sequence = 5, .target = 17, .receiver = 17, .route = 5, .overlay = 11, .kind = K::Click, .consumed = true});
    check(input_report(input, tree, 3, input_routes(input)).summary.contains("浮层 #11"),
          "overlay not in initial sample");
    FrameTraceSnapshot sample {.renderer = RenderApi::Software};
    check(frame_report(sample, tree, 0).summary.contains("没有成功提交帧"), "empty frame history");
    sample.frames = {
        {.submitted = 2, .duration = std::chrono::milliseconds(2)},
        {.submitted     = 3,
         .layouts       = 1,
         .invalidations = {2, 42, 42, Rect {1, 2, 100, 24}},
         .duration      = std::chrono::milliseconds(10)},
        {.submitted = 4, .duration = std::chrono::milliseconds(1)}
    };
    const auto stats = frame_stats(sample);
    check(stats.frequent_last == 42 && stats.last_frames == 1 && stats.unchanged == 1, "frame source totals");
    auto peak = slowest_frame(sample);
    auto perf = frame_report(sample, tree, peak);
    check(peak == 1 && perf.metrics.contains("P50 2.000") && perf.metrics.contains("P95 10.000"),
          "nearest rank percentiles");
    check(perf.steps.contains("100 × 24 dp") && perf.steps.contains("实际重绘  0 像素") && perf.steps.contains("#42"),
          "recorded frame");
    InputTraceSnapshot paired {.dropped = 3};
    paired.records = {
        {.frame = 1, .target = 11, .receiver = 11, .kind = InputEvent::Kind::Wheel},
        {.frame = 2, .target = 42, .receiver = 42, .kind = InputEvent::Kind::Down, .consumed = true},
        {.frame = 3, .target = 42, .receiver = 42, .kind = InputEvent::Kind::Up},
        {.frame = 4, .target = 42, .receiver = 42, .kind = InputEvent::Kind::Key}
    };
    auto interval = frame_report(sample, tree, peak, &paired);
    check(interval.steps.contains("提交前输入  1 条交付") && interval.steps.contains("按下") &&
              interval.steps.contains("已消费") && !interval.steps.contains("释放") &&
              !interval.steps.contains("滚轮") && interval.title.contains("丢失 3 条交付") &&
              interval.steps.contains("1 条交付在保留帧范围外"),
          "input belongs to following submission only");
    paired.records.resize(11, paired.records[1]);
    const auto inputs = frame_inputs(sample, peak, &paired);
    check(inputs.deliveries == 8 && inputs.routes.size() == 6 && inputs.outside == 1, "visible delivery rows");
    paired.scene = 1;
    check(frame_report(sample, tree, peak, &paired).steps.contains("输入追踪不可用"), "reject unrelated input trace");
    sample.renderer = RenderApi::Vulkan;
    sample.dropped  = 5;
    auto gpu        = frame_report(sample, tree, 0);
    check(gpu.steps.contains("GPU 执行时间不可用") && !gpu.steps.contains("实际重绘") &&
              gpu.title.contains("丢失 5 帧"),
          "gpu evidence and history loss");
    sample.frames[0].resources = {.image_uploads = 2, .image_textures = 2};
    sample.frames[1].resources = {.image_uploads = 5, .retired_images = 2, .image_textures = 1};
    check(!frame_textures(sample, 0)[1].delta, "first retained frame has no reliable baseline");
    const auto image = frame_textures(sample, 1)[1];
    check(image.live == 1 && image.delta && image.delta->created == 1 && image.delta->retired == 2 &&
              image.delta->uploaded == 3,
          "texture columns use adjacent counters");
    check(!frame_textures(sample, 2)[1].delta, "counter reset is not a zero delta");
    return failures ? 1 : 0;
}
