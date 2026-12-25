#pragma once
#include "layout.hpp"
#include <unordered_map>

namespace StudioLayout
{
    inline str input_kind(InputEvent::Kind kind)
    {
        using K = InputEvent::Kind;
        switch (kind)
        {
        case K::Down:
            return "按下";
        case K::Up:
            return "释放";
        case K::Click:
            return "点击";
        case K::DoubleClick:
            return "双击";
        case K::Wheel:
            return "滚轮";
        case K::Focus:
            return "获得焦点";
        case K::Blur:
            return "失去焦点";
        case K::Key:
            return "按键";
        case K::Text:
            return "文本提交";
        case K::Composition:
            return "预编辑";
        case K::Context:
            return "上下文请求";
        case K::LongPress:
            return "长按";
        case K::Cancel:
            return "取消";
        case K::TouchDown:
            return "触点按下";
        case K::TouchUp:
            return "触点释放";
        case K::TouchCancel:
            return "触点取消";
        case K::TouchMove:
            return "触点移动";
        case K::Move:
            return "指针移动";
        case K::PointerEnter:
            return "指针进入";
        case K::PointerLeave:
            return "指针离开";
        }
        return "未知事件";
    }

    struct InputReport
    {
        str    title, summary, note, routes;
        size_t initial {};
    };

    using InputRoutes = std::vector<std::vector<const InputTraceRecord *>>;

    inline InputRoutes input_routes(const InputTraceSnapshot &sample)
    {
        using K = InputEvent::Kind;
        InputRoutes                     routes;
        std::unordered_map<u64, size_t> index;
        for (const auto &r : sample.records)
        {
            auto [it, added] = index.try_emplace(r.route, routes.size());
            if (added)
            {
                routes.emplace_back();
            }
            routes[it->second].push_back(&r);
        }
        // Keep consecutive wheels distinct, even when they share a frame and have no operation ID.
        const auto primary = [](const auto &route)
        {
            const auto kind = route.front()->kind;
            return kind != K::Focus && kind != K::Blur && kind != K::Move && kind != K::TouchMove &&
                   kind != K::PointerEnter && kind != K::PointerLeave;
        };
        std::stable_partition(routes.rbegin(), routes.rend(), primary);
        return routes;
    }

    inline InputReport input_report(const InputTraceSnapshot &sample, const InspectionTree &tree, NodeId selected,
                                    const InputRoutes &routes, bool verbose = true)
    {
        using K = InputEvent::Kind;

        const auto node = [&](NodeId id) -> str
        {
            if (!id)
            {
                return "无";
            }
            const auto *item = find(tree, id);
            return item && !item->type.empty() ? std::format("{} #{}", item->type, id) : std::format("#{}", id);
        };
        InputReport report;
        report.title = std::format("输入追踪  ·  会话 {}  ·  {} 条交付", sample.session, sample.records.size());
        if (sample.dropped)
        {
            report.title += std::format("  ·  不完整，丢失 {} 条", sample.dropped);
        }
        report.summary = sample.records.empty() ? "没有记录到控件交付" : "按路由查看输入交付";
        size_t shown {};
        bool   summarized {};
        size_t deliveries {};
        for (auto it = routes.rbegin(); it != routes.rend(); ++it)
        {
            const auto &first   = *it->front();
            const auto &last    = *it->back();
            const auto  kind    = input_kind(first.kind);
            const bool  partial = first.route != first.sequence;
            deliveries += it->size();
            if (!summarized && (first.kind == K::Click || first.kind == K::Down || first.kind == K::Wheel ||
                                first.kind == K::Key || first.kind == K::TouchDown))
            {
                summarized     = true;
                report.initial = deliveries - 1;
                if (first.overlay && first.target != selected)
                {
                    report.summary = first.overlay == first.target
                                         ? std::format("浮层 #{} 收到{}，当前选中 #{}", first.overlay, kind, selected)
                                         : std::format("{}目标 #{} 位于浮层 #{}", kind, first.target, first.overlay);
                }
                else if (last.consumed && last.receiver != first.target)
                {
                    report.summary = std::format("{}由 #{} 接手，原目标 #{}", kind, last.receiver, first.target);
                }
                else
                {
                    report.summary = last.consumed ? std::format("{}由目标 #{} 消费", kind, first.target)
                                                   : std::format("{}未被消费，目标 #{}", kind, first.target);
                }
            }
            if (!verbose || shown == 32)
            {
                if (summarized)
                {
                    break;
                }
                continue;
            }
            if (shown++)
            {
                report.routes += "\n\n";
            }
            report.routes += std::format("{}  ·  路由 {}  ·  帧 {}{}", kind, first.route, first.frame,
                                         partial ? "  ·  起始缺失" : "");
            report.routes +=
                std::format("\n目标  {}{}", node(first.target), first.target == selected ? "  ·  选中" : "");
            if (first.overlay)
            {
                report.routes += std::format("  ·  浮层 #{}", first.overlay);
            }
            if (first.kind == K::Wheel)
            {
                report.routes += std::format("\n滚轮位移  ({:g}, {:g}) dp", first.wheel.x + 0.f, first.wheel.y + 0.f);
            }
            if ((first.source == InputSource::Mouse || first.source == InputSource::Touch) && first.kind != K::Focus &&
                first.kind != K::Blur)
            {
                report.routes +=
                    std::format("\n窗口位置  ({:g}, {:g}) dp", first.root_position.x, first.root_position.y);
            }
            if (first.parent_overlay)
            {
                report.routes += std::format("\n上层浮层 #{}    锚点所属浮层 #{}", first.overlay, first.parent_overlay);
            }
            if (first.clip_count)
            {
                report.routes += std::format("\n接收位置  ({:g}, {:g}) dp", first.position.x, first.position.y);
                auto layer = [&](str label, Rect r)
                {
                    report.routes +=
                        std::format("\n{}  ({:.1f}, {:.1f})  {:.1f} × {:.1f}", label, r.x, r.y, r.width, r.height);
                };
                for (size_t i = 0; i < first.clip_count; ++i)
                {
                    const auto &clip = first.clips[i];
                    layer(std::format("{}裁剪 #{}", clip.overlay ? "浮层" : "", clip.node), clip.clip);
                }
                if (first.clips_truncated)
                {
                    report.routes += "\n裁剪路径已截断";
                }
                if (first.paint_clip)
                {
                    layer("绘制裁剪", *first.paint_clip);
                    if (first.clips[0].clip.contains(first.root_position) &&
                        !first.paint_clip->contains(first.root_position))
                    {
                        report.routes += "\n命中点在绘制区域外";
                    }
                }
                else
                {
                    report.routes += "\n本次未采到绘制裁剪";
                }
            }
            report.routes += std::format("\n焦点  {}    捕获  {}", node(first.focused), node(first.captured));
            const auto *previous = &first;
            for (const auto *r : *it)
            {
                if (r->focused != previous->focused || r->captured != previous->captured)
                {
                    report.routes += std::format("\n焦点  {}    捕获  {}", node(r->focused), node(r->captured));
                }
                previous = r;
                report.routes += std::format("\n{}  {}  ·  {}{}", r->sequence, node(r->receiver),
                                             r->consumed ? "已消费" : "未消费", r->intercepted ? "  ·  已拦截" : "");
            }
        }
        report.note = std::format("选中 #{}    显示 {} / {} 组路由，操作优先", selected, shown, routes.size());
        return report;
    }
} // namespace StudioLayout
