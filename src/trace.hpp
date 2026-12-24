#pragma once
#include "layout.hpp"
#include <cmath>
#include <unordered_map>

namespace StudioLayout
{
    inline str trace_summary(const LayoutTrace &trace)
    {
        if (trace.state == LayoutTraceState::NoLayout)
        {
            return "等待结束，目标没有发生新布局。";
        }
        if (trace.state == LayoutTraceState::Discarded)
        {
            return "候选帧未提交，没有可用的布局结果。";
        }
        if (trace.state == LayoutTraceState::Stale)
        {
            return "控件已失效，请刷新后重新选择。";
        }
        if (trace.state != LayoutTraceState::Accepted)
        {
            return "正在等待布局。";
        }
        if (trace.runs.empty())
        {
            return "本帧没有可用的文字排版数据";
        }
        auto run = std::ranges::find_if(trace.runs,
                                        [](const auto &r)
                                        {
                                            return r.width > r.available;
                                        });
        if (run == trace.runs.end())
        {
            run = std::ranges::find(trace.runs, true, &LayoutTextMetrics::clipped);
        }
        if (run == trace.runs.end() && trace.runs_truncated)
        {
            return "已记录段未见超宽，后续文字未知";
        }
        if (run == trace.runs.end())
        {
            run = trace.runs.begin();
        }
        const auto &t     = *run;
        const auto prefix = trace.runs.size() > 1 ? std::format("第 {} 段 · ", 1 + (run - trace.runs.begin())) : str {};
        if (t.width > t.available)
        {
            return prefix + std::format("文字宽度超出可用空间 {:g} dp", t.width - t.available);
        }
        if (t.clipped)
        {
            return prefix + "文字宽度未超出，绘制时有字形被裁剪";
        }
        return "文字宽度未超出，未报告字形裁剪";
    }

    inline str trace_geometry(const LayoutTrace &trace)
    {
        for (auto it = trace.steps.rbegin(); it != trace.steps.rend(); ++it)
        {
            const auto *a = std::get_if<ArrangeStep>(&it->data);
            if (!a || it->node != trace.node)
            {
                continue;
            }
            InspectionNode node;
            node.has_layout = true;
            node.bounds     = a->bounds;
            node.clip       = a->clip;
            auto line       = std::format("边界宽 {:g} dp    裁剪宽 {:g} dp", a->bounds.width, a->clip.width);
            if (a->clip.width < a->bounds.width || a->clip.height < a->bounds.height)
            {
                line += "    " + geometry(node).summary;
            }
            return line;
        }
        return "本次记录没有选中节点的排列步骤";
    }

    inline str trace_steps(const LayoutTrace &trace)
    {
        auto number = [](float f)
        {
            return std::isinf(f) ? str("不限") : std::format("{:.1f}", f);
        };
        auto size = [&](Point p)
        {
            return number(p.x) + " × " + number(p.y);
        };
        auto rect = [&](Rect r)
        {
            return std::format("({:g}, {:g})  {}", r.x, r.y, size({r.width, r.height}));
        };
        str text;
        if (trace.runs.size() > 1)
        {
            size_t n {};
            for (const auto &r : trace.runs)
            {
                text += std::format("第 {} 段    文字 {:g} / 可用 {:g} dp{}{}\n", ++n, r.width, r.available,
                                    r.width > r.available ? "  超宽" : "", r.clipped ? "  裁剪" : "");
            }
            text += "\n";
        }
        unsigned                             index {};
        std::unordered_map<NodeId, unsigned> measured;
        for (const auto &step : trace.steps)
        {
            if (index)
            {
                text += "\n\n";
            }
            text += std::format("{:02}  #{}  ", ++index, step.node);
            if (auto *m = std::get_if<MeasureStep>(&step.data))
            {
                measured[step.node] = index;
                text += std::format("测量{}\n传入  {}    内部  {}\n内容  {}\n返回（含外距）  {}",
                                    step.node == trace.node ? " · 选中" : "", size(m->available), size(m->inner),
                                    size(m->content), size(m->desired));
            }
            else
            {
                const auto &a           = std::get<ArrangeStep>(step.data);
                const auto  measurement = measured.find(step.node);
                const auto  reference   = measurement == measured.end()
                                              ? str("未见测量")
                                              : std::format("最近测量 {:02}", measurement->second);
                text += std::format("排列{}{}  ·  {}\n槽位  {}\n边界  {}\n传入裁剪  {}\n最终裁剪  {}",
                                    step.node == trace.node ? " · 选中" : "",
                                    step.parent ? std::format("  ·  父级 #{}", step.parent) : "", reference,
                                    rect(a.slot), rect(a.bounds), rect(a.inherited_clip), rect(a.clip));
            }
        }
        return text.empty() ? "本次布局未经过选中路径" : text;
    }
} // namespace StudioLayout
