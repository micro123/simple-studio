#pragma once
#include "input.hpp"
#include <map>

namespace StudioLayout
{
    inline size_t slowest_frame(const FrameTraceSnapshot &sample)
    {
        return std::ranges::max_element(sample.frames, {}, &FrameTraceRecord::duration) - sample.frames.begin();
    }

    struct FrameReport
    {
        str title, summary, metrics, steps;
    };

    inline FrameReport frame_report(const FrameTraceSnapshot &sample, const InspectionTree &tree, size_t index,
                                    const InputTraceSnapshot *input = nullptr)
    {
        auto ms = [](Duration v)
        {
            return std::chrono::duration<double, std::milli>(v).count();
        };
        auto node = [&](NodeId id)
        {
            const auto *n = find(tree, id);
            return n ? identity(*n) : std::format("#{}", id);
        };
        const auto  count = sample.frames.size();
        FrameReport report;
        report.title = std::format("帧分析  ·  {} 帧  ·  {:.2f} 秒", count, ms(sample.elapsed) / 1000);
        if (sample.dropped)
        {
            report.title += std::format("\n不完整，丢失 {} 帧", sample.dropped);
        }
        const bool paired = input && input->window == sample.window && input->scene == sample.scene;
        if (paired && input->dropped)
        {
            report.title += std::format("\n输入不完整，丢失 {} 条交付", input->dropped);
        }
        if (!count)
        {
            report.summary = "采集期间没有成功提交帧";
            report.metrics = "没有可供比较的帧耗时";
            report.steps   = paired ? std::format("记录了 {} 条输入交付，无提交帧可关联。", input->records.size())
                                    : "输入追踪不可用，无法关联。";
            return report;
        }
        std::vector<Duration>    times;
        std::map<NodeId, size_t> sources;
        for (const auto &f : sample.frames)
        {
            times.push_back(f.duration);
            if (f.invalidations.last)
            {
                ++sources[f.invalidations.last];
            }
        }
        std::ranges::sort(times);
        report.summary = "未观察到控件失效请求";
        if (!sources.empty())
        {
            auto [id, n]   = *std::ranges::max_element(sources, {},
                                                       [](const auto &item)
                                                       {
                                                         return item.second;
                                                       });
            report.summary = std::format("{} 是 {} 帧的最后请求者", node(id), n);
            if (sample.renderer == RenderApi::Software)
            {
                const auto unchanged = std::ranges::count_if(sample.frames,
                                                             [id](const auto &f)
                                                             {
                                                                 return f.invalidations.last == id && !f.raster_pixels;
                                                             });
                report.summary += std::format("\n其中 {} 帧实际重绘为 0 像素", unchanged);
            }
        }
        report.metrics       = std::format("P50 {:.3f}   P95 {:.3f}   最慢 {:.3f} ms", ms(times[(count - 1) / 2]),
                                           ms(times[(95 * count - 1) / 100]), ms(times.back()));
        const auto &f        = sample.frames[index];
        const auto &v        = f.invalidations;
        const auto &t        = f.timings;
        const bool  software = sample.renderer == RenderApi::Software;
        const auto  api      = software ? "软件" : sample.renderer == RenderApi::Vulkan ? "Vulkan" : "OpenGL";
        auto       &s        = report.steps;
        s = std::format("帧 #{}  ·  {:.3f} ms  ·  {} / {}{}", f.submitted, ms(f.duration), index + 1, count,
                        f.duration == times.back() ? "   最慢" : "");
        if (paired)
        {
            // Input records name the last successful submission on entry to delivery.
            size_t deliveries {}, outside {};
            str    routes;
            for (const auto &r : input->records)
            {
                if (r.frame + 1 < sample.frames.front().submitted || r.frame >= sample.frames.back().submitted)
                {
                    ++outside;
                }
                if (r.frame + 1 != f.submitted)
                {
                    continue;
                }
                ++deliveries;
                if (deliveries <= 6)
                {
                    routes += std::format("\n{}  #{}  →  {}{}  {:.3f} ms", input_kind(r.kind), r.target,
                                          node(r.receiver), r.consumed ? "  已消费" : "", ms(r.duration));
                }
            }
            s += std::format("\n提交前输入  {} 条交付  ·  按提交顺序关联", deliveries);
            s += routes;
            if (deliveries > 6)
            {
                s += std::format("\n另有 {} 条交付未展开", deliveries - 6);
            }
            if (outside)
            {
                s += std::format("\n整个采集另有 {} 条交付在保留帧范围外", outside);
            }
        }
        else
        {
            s += "\n输入追踪不可用，无法关联";
        }
        s += v.last ? std::format("\n最近请求  {}  ·  共 {} 次", node(v.last), v.count) : "\n未观察到控件请求";
        if (!v.sources.empty())
        {
            s += std::format("\n{} 个已知来源    同帧合并 {} 次", v.sources.size(), v.count - 1);
            for (const auto &source : v.sources)
            {
                s += std::format("\n#{}    布局 {}    重绘 {}", source.node, source.layout, source.paint);
            }
            if (v.untracked)
            {
                s += std::format("\n另有 {} 次请求未分组", v.untracked);
            }
        }
        s += std::format("\n实际布局  {} 次", f.layouts);
        if (v.layout)
        {
            s += std::format("  ·  布局请求 #{}", v.layout);
        }
        if (v.arranged)
        {
            auto r = *v.arranged;
            s += std::format("\n排列边界  ({:g}, {:g})  {:g} × {:g} dp", r.x, r.y, r.width, r.height);
        }
        s += std::format("\n\n{}  ·  窗口线程耗时（ms）\n准备  {:.3f}      布局  {:.3f}\n录制  {:.3f}      {}  "
                         "{:.3f}\n呈现  {:.3f}      接纳  {:.3f}",
                         api, ms(t.setup), ms(t.layout), ms(t.record), software ? "光栅" : "提交", ms(t.render),
                         ms(t.swap), ms(t.accept));
        s += software ? std::format("\n实际重绘  {} 像素", f.raster_pixels) : "\nGPU 执行时间不可用";
        return report;
    }
} // namespace StudioLayout
