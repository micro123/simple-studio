#pragma once
#include "input.hpp"
#include <map>

namespace StudioLayout
{
    inline size_t slowest_frame(const FrameTraceSnapshot &sample)
    {
        return std::ranges::max_element(sample.frames, {}, &FrameTraceRecord::duration) - sample.frames.begin();
    }

    inline double milliseconds(Duration value)
    {
        return std::chrono::duration<double, std::milli>(value).count();
    }

    struct FrameStats
    {
        Duration p50 {}, p95 {}, maximum {};
        NodeId   frequent_last {};
        size_t   last_frames {}, unchanged {};
    };

    inline FrameStats frame_stats(const FrameTraceSnapshot &sample)
    {
        FrameStats               stats;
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
        if (!times.empty())
        {
            std::ranges::sort(times);
            stats.p50     = times[(times.size() - 1) / 2];
            stats.p95     = times[(95 * times.size() - 1) / 100];
            stats.maximum = times.back();
        }
        for (auto [id, count] : sources)
        {
            if (count > stats.last_frames)
            {
                stats.frequent_last = id;
                stats.last_frames   = count;
            }
        }
        if (stats.frequent_last && sample.renderer == RenderApi::Software)
        {
            stats.unchanged =
                std::ranges::count_if(sample.frames,
                                      [&](const auto &f)
                                      {
                                          return f.invalidations.last == stats.frequent_last && !f.raster_pixels;
                                      });
        }
        return stats;
    }

    struct FrameInputs
    {
        const InputTraceSnapshot             *sample {};
        std::vector<const InputTraceRecord *> routes;
        size_t                                deliveries {}, outside {};
    };

    inline FrameInputs frame_inputs(const FrameTraceSnapshot &sample, size_t index, const InputTraceSnapshot *input)
    {
        if (!input || input->window != sample.window || input->scene != sample.scene)
        {
            return {};
        }
        FrameInputs result {input};
        // Input records name the last successful submission on entry to delivery.
        for (const auto &r : input->records)
        {
            if (sample.frames.empty() || r.frame + 1 < sample.frames.front().submitted ||
                r.frame >= sample.frames.back().submitted)
            {
                ++result.outside;
            }
            else if (r.frame + 1 == sample.frames[index].submitted)
            {
                ++result.deliveries;
                if (result.deliveries <= 6)
                {
                    result.routes.push_back(&r);
                }
            }
        }
        return result;
    }

    struct TextureDelta
    {
        u64 created, retired, uploaded;
    };

    struct TextureRow
    {
        const char                 *name;
        u64                         live;
        std::optional<TextureDelta> delta;
    };

    inline std::array<TextureRow, 2> frame_textures(const FrameTraceSnapshot &sample, size_t index)
    {
        const auto &r = sample.frames[index].resources;
        const auto &b = index ? sample.frames[index - 1].resources : sample.initial;
        auto        row =
            [&](const char *name, u64 FrameResources::*live, u64 FrameResources::*retired, u64 FrameResources::*uploads)
        {
            TextureRow result {name, r.*live, {}};
            if ((!index && sample.dropped) || r.*retired < b.*retired || r.*uploads < b.*uploads)
            {
                return result;
            }
            const auto released = r.*retired - b.*retired;
            if (r.*live + released >= b.*live)
            {
                result.delta = TextureDelta {r.*live + released - b.*live, released, r.*uploads - b.*uploads};
            }
            return result;
        };
        return {row("图集", &FrameResources::atlas_textures, &FrameResources::retired_pages,
                    &FrameResources::atlas_uploads),
                row("图片", &FrameResources::image_textures, &FrameResources::retired_images,
                    &FrameResources::image_uploads)};
    }

    struct FrameReport
    {
        str title, summary, metrics, steps;
    };

    inline FrameReport frame_report(const FrameTraceSnapshot &sample, const InspectionTree &tree, size_t index,
                                    const InputTraceSnapshot *input = nullptr)
    {
        auto ms   = milliseconds;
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
        const auto inputs = frame_inputs(sample, index, input);
        const bool paired = inputs.sample != nullptr;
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
        const auto stats = frame_stats(sample);
        report.summary   = "未观察到控件失效请求";
        if (stats.frequent_last)
        {
            report.summary = std::format("{} 是 {} 帧的最后请求者", node(stats.frequent_last), stats.last_frames);
            if (sample.renderer == RenderApi::Software)
            {
                report.summary += std::format("\n其中 {} 帧实际重绘为 0 像素", stats.unchanged);
            }
        }
        report.metrics =
            std::format("P50 {:.3f}   P95 {:.3f}   最慢 {:.3f} ms", ms(stats.p50), ms(stats.p95), ms(stats.maximum));
        const auto &f        = sample.frames[index];
        const auto &v        = f.invalidations;
        const auto &t        = f.timings;
        const bool  software = sample.renderer == RenderApi::Software;
        const auto  api      = software ? "软件" : sample.renderer == RenderApi::Vulkan ? "Vulkan" : "OpenGL";
        auto       &s        = report.steps;
        s = std::format("帧 #{}  ·  {:.3f} ms  ·  {} / {}{}", f.submitted, ms(f.duration), index + 1, count,
                        f.duration == stats.maximum ? "   最慢" : "");
        if (paired)
        {
            s += std::format("\n提交前输入  {} 条交付  ·  按提交顺序关联", inputs.deliveries);
            for (auto *r : inputs.routes)
            {
                s += std::format("\n{}  #{}  →  {}{}  {:.3f} ms", input_kind(r->kind), r->target, node(r->receiver),
                                 r->consumed ? "  已消费" : "", ms(r->duration));
            }
            if (inputs.deliveries > inputs.routes.size())
            {
                s += std::format("\n另有 {} 条交付未展开", inputs.deliveries - inputs.routes.size());
            }
            if (inputs.outside)
            {
                s += std::format("\n整个采集另有 {} 条交付在保留帧范围外", inputs.outside);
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
        auto show = [&](const char *label, const FrameHotspot &h)
        {
            if (h.calls)
            {
                s += std::format("\n{}  {} 次  ·  {:.3f} ms  {}", label, h.calls, ms(h.peak), node(h.node));
            }
        };
        if (auto &r = f.damage; r)
        {
            s += std::format("\n区域  ({}, {})   {} × {} px", r->x, r->y, r->width, r->height);
        }
        s += "\n\n单次热点  ·  主机时间";
        show("绘制", v.draw);
        show("绑定", v.binding);
        show("测量", v.measure);
        show("排列", v.arrange);
        auto &r = f.resources;
        if (!software)
        {
            s += std::format("\n\n纹理驻留  图集 {}  图片 {}  ·  {} B", r.atlas_textures, r.image_textures,
                             r.image_bytes);
            for (auto &[name, live, delta] : frame_textures(sample, index))
            {
                if (!delta)
                {
                    s += std::format("\n{}  计数不连续，变化未知", name);
                    continue;
                }
                s += std::format("\n{}  创建 {}  释放 {}  上传 {}", name, delta->created, delta->retired,
                                 delta->uploaded);
            }
        }
        return report;
    }
} // namespace StudioLayout
