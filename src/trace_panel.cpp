#include "trace_panel.hpp"
#include "input.hpp"
#include "inspection_rows.hpp"
#include "trace.hpp"
#include <iostream>

namespace StudioUi
{
    using namespace StudioLayout;

    namespace
    {
        str pair_text(Point p)
        {
            auto value = [](float v)
            {
                return std::isinf(v) ? str("不限") : std::format("{:g}", v + 0.f);
            };
            return value(p.x) + " × " + value(p.y);
        }

        void field(Container &parent, const FluentPalette &colors, str key, str value)
        {
            auto &line = row(parent, {106, 0}, 23);
            cell(line, std::move(key), colors.secondary_text, Alignment::Start, 13);
            cell(line, std::move(value), colors.text, Alignment::End);
        }

        void note(Container &parent, str value, Color ink, float size = 14)
        {
            label(parent, std::move(value), ink, size, 500)->set_wrap(true);
        }

        class WidthBar final: public Control
        {
            float fraction;
            Color ink, track;

        public:
            WidthBar(float ratio, Color color, Color background): fraction(ratio), ink(color), track(background) {}

            void on_draw(DrawContext &d) override
            {
                auto size = arranged_size();
                d.fill({0, 0, size.x, size.y}, track);
                d.fill({0, 0, size.x * fraction, size.y}, ink);
            }
        };

        class Diagram final: public Control
        {
            ArrangeStep          data;
            std::array<Color, 4> inks;

        public:
            Diagram(ArrangeStep a, std::array<Color, 4> colors): data(a), inks(colors) {}

            void on_draw(DrawContext &d) override
            {
                const Rect boxes[] = {data.inherited_clip, data.slot, data.bounds, data.clip};
                auto       size    = arranged_size();
                float      x = data.bounds.x, y = data.bounds.y, right = x, bottom = y;
                for (auto r : boxes)
                {
                    x      = std::min(x, r.x);
                    y      = std::min(y, r.y);
                    right  = std::max(right, r.x + r.width);
                    bottom = std::max(bottom, r.y + r.height);
                }
                float scale =
                    std::min((size.x - 12) / std::max(1.f, right - x), (size.y - 12) / std::max(1.f, bottom - y));
                Point origin {(size.x - (right - x) * scale) / 2, (size.y - (bottom - y) * scale) / 2};
                d.fill({0, 0, size.x, size.y}, d.style().background);
                for (size_t i = 0; i < 4; ++i)
                {
                    const auto r = boxes[i];
                    float      l = origin.x + (r.x - x) * scale, t = origin.y + (r.y - y) * scale;
                    float      b = t + r.height * scale, e = l + r.width * scale;
                    Point      path[] = {
                        {l, t},
                        {e, t},
                        {e, b},
                        {l, b},
                        {l, t}
                    };
                    // Nested strokes keep coincident limits visible without shifting their coordinates.
                    d.polyline(path, inks[i], float(7 - i * 2));
                }
            }
        };
    } // namespace

    TracePanel::TracePanel(Container &host, const FluentPalette &palette, bool log)
        : details(host), colors(palette), verbose(log)
    {
        take(links.add(details.input.connect(
            [this](InputEvent &event)
            {
                using K = Platform::Key;
                if (count() && event.kind == InputEvent::Kind::Key && event.pressed && !event.handled &&
                    !Platform::has_flag(event.modifiers, Platform::ModifierFlags::Alt) &&
                    !Platform::has_flag(event.modifiers, Platform::ModifierFlags::Control) &&
                    (event.key == K::Left || event.key == K::Right))
                {
                    event.handle();
                    step(event.key == K::Left ? -1 : 1);
                }
            })));
        panel = add<Container>(host, {
                                         .padding = {12, 10},
                                         .gap     = 7
        });
        take(panel->set_style({.background = colors.canvas}));
        overview    = add<Container>(*panel, {.gap = 4});
        navigation  = add<Container>(*panel, {.height = 30.f, .gap = 8}, Flow::Row);
        auto action = [&](str text, int direction)
        {
            auto *button  = add<Button>(*navigation, {.width = 76.f, .height = 30.f}, text);
            auto  content = std::make_unique<TextBlock>(text);
            take(content->set_layout(
                {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
            take(button->set_content(std::move(content)));
            take(apply_fluent_button(*button, colors, false));
            take(button->set_style_transition({}));
            take(links.add(button->clicked.connect(
                [this, direction]
                {
                    step(direction);
                })));
            return button;
        };
        previous = action("上一项", -1);
        position =
            label(*navigation, "", colors.secondary_text, 13, 500,
                  {.flex = 1, .horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center});
        next = action("下一项", 1);
        list = add<Container>(*panel, {.gap = 3});
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto *item = rows[i] = add<Button>(*list,
                                               {
                                                   .height  = 32.f,
                                                   .padding = {8, 2}
            },
                                               "");
            take(links.add(item->clicked.connect(
                [this, i]
                {
                    select(first + i);
                })));
        }
        body = add<Container>(*panel, {.gap = 3});
        label(*panel, "以下为采集前快照  ·  F5 刷新", colors.secondary_text, 13);
        hide();
    }

    void TracePanel::hide()
    {
        take(panel->set_visibility(Visibility::Collapsed));
        deliveries.clear();
        snapshot = {};
        trace    = {};
        names.clear();
        first = selected = 0;
    }

    void TracePanel::message(str title, str summary)
    {
        hide();
        overview->clear();
        body->clear();
        take(navigation->set_visibility(Visibility::Collapsed));
        take(list->set_visibility(Visibility::Collapsed));
        take(panel->set_visibility(Visibility::Visible));
        note(*overview, std::move(title), colors.accent, 15);
        note(*overview, std::move(summary), colors.text, 15);
        details.set_scroll({});
    }

    void TracePanel::begin(const InspectionTree &tree, str caption, str summary)
    {
        message(std::move(caption), std::move(summary));
        for (const auto &n : tree.nodes)
        {
            names.emplace(n.id, identity(n));
        }
    }

    str TracePanel::node(NodeId id) const
    {
        if (!id)
        {
            return "无";
        }
        auto it = names.find(id);
        return it == names.end() ? std::format("#{}（快照外）", id) : it->second;
    }

    void TracePanel::layout(const LayoutTrace &sample, const InspectionTree &tree)
    {
        begin(tree,
              std::format("布局追踪   /   #{}    帧 {}    {} 步", sample.node, sample.submitted, sample.steps.size()),
              trace_summary(sample));
        trace = sample;
        if (trace.runs_truncated || trace.truncated)
        {
            note(*overview,
                 str(trace.runs_truncated ? "文字记录已截断  " : "") + (trace.truncated ? "布局步骤已截断" : ""),
                 colors.info_text);
        }
        float scale = 1;
        for (const auto &run : trace.runs)
        {
            if (std::isfinite(run.available))
            {
                scale = std::max(scale, run.available);
            }
            scale = std::max(scale, run.width);
        }
        size_t part = 0;
        for (const auto &run : trace.runs)
        {
            bool  wide = run.width > run.available;
            auto &head = row(*overview, {0, 0}, 22);
            cell(head, std::format("第 {} 段", ++part), colors.secondary_text);
            cell(head, str(wide ? "超宽" : "宽度内") + (run.clipped ? "  /  字形裁剪" : "  /  无裁剪"), colors.accent,
                 Alignment::End);
            auto width = [&](str key, float value, Color ink)
            {
                auto &line = row(*overview, {46, 0, 88}, 18);
                cell(line, key, colors.secondary_text);
                add<WidthBar>(line, {.height = 7.f, .vertical_alignment = Alignment::Center},
                              std::isfinite(value) ? value / scale : 0.f, ink, colors.pressed);
                cell(line, std::isfinite(value) ? std::format("{:g} dp", value) : "不限", colors.text, Alignment::End);
            };
            width("可用", run.available, colors.secondary_text);
            width("排版", run.width, colors.accent);
        }
        if (trace.steps.empty())
        {
            note(*overview, "本次布局未经过选中路径", colors.secondary_text);
            return;
        }
        size_t initial = 0;
        for (size_t i = 0; i < trace.steps.size(); ++i)
        {
            const auto &s = trace.steps[i];
            if (s.node == trace.node && std::holds_alternative<ArrangeStep>(s.data))
            {
                initial = i;
            }
        }
        select(initial);
    }

    void TracePanel::input(InputTraceSnapshot sample, const InspectionTree &tree, NodeId target)
    {
        auto routes = input_routes(sample);
        auto report = input_report(sample, tree, target, routes, verbose);
        if (verbose)
        {
            std::cout << report.title << " " << report.summary << "\n" << report.routes << std::endl;
        }
        begin(tree, report.title, report.summary);
        if (routes.empty())
        {
            return;
        }
        snapshot = std::move(sample);
        note(*overview, std::format("选中 #{}   /   {} 组路由   ·   操作优先，组内按交付顺序", target, routes.size()),
             colors.secondary_text, 13);
        for (auto it = routes.rbegin(); it != routes.rend(); ++it)
        {
            deliveries.insert(deliveries.end(), it->begin(), it->end());
        }
        select(report.initial);
    }

    size_t TracePanel::count() const
    {
        return trace.steps.size() + deliveries.size();
    }

    void TracePanel::step(int direction)
    {
        if (direction < 0 && selected > 0)
        {
            select(selected - 1);
        }
        else if (direction > 0 && selected + 1 < count())
        {
            select(selected + 1);
        }
        else
        {
            return;
        }
        details.set_scroll({});
    }

    void TracePanel::select(size_t index)
    {
        selected = index;
        first    = index / rows.size() * rows.size();
        take(list->set_visibility(Visibility::Visible));
        take(navigation->set_visibility(Visibility::Visible));
        take(previous->set_enabled(index > 0));
        take(next->set_enabled(index + 1 < count()));
        take(position->set_text(std::format("{} / {}    ←  /  →", index + 1, count())));
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto      *button = rows[i];
            const auto n      = first + i;
            take(button->set_visibility(n < count() ? Visibility::Visible : Visibility::Collapsed));
            if (n >= count())
            {
                continue;
            }
            str key, title, value;
            if (deliveries.empty())
            {
                const auto &s = trace.steps[n];
                const auto *m = std::get_if<MeasureStep>(&s.data);
                key           = std::format("{:02}  {}", n + 1, m ? "测量" : "排列");
                title         = node(s.node);
                auto r        = m ? Rect {} : std::get<ArrangeStep>(s.data).bounds;
                value         = pair_text(m ? m->desired : Point {r.width, r.height}) + " dp";
            }
            else
            {
                const auto &r      = *deliveries[n];
                bool        follow = n > first && deliveries[n - 1]->route == r.route;
                key = follow ? std::format("   ↳  {}", r.sequence) : std::format("{}  {}", r.route, input_kind(r.kind));
                title = node(r.receiver);
                value =
                    r.intercepted ? (r.consumed ? "拦截 · 消费" : "拦截 · 未消费") : (r.consumed ? "已消费" : "未消费");
            }
            bool active = n == index;
            take(apply_fluent_button(*button, colors, active));
            // Cell text changes immediately, so switch the contrasting background in the same frame.
            take(button->set_style_transition({}));
            take(button->set_text(key + "  " + title + "  " + value));
            auto content = std::make_unique<Container>(Flow::Grid);
            take(content->set_layout({
                .padding = {5, 0}
            }));
            take(content->set_grid_columns(
                {GridTrack::pixels(96), GridTrack::star(), GridTrack::pixels(deliveries.empty() ? 122 : 94)}));
            take(content->set_grid_rows({GridTrack::star()}));
            cell(*content, key, active ? colors.on_accent : colors.secondary_text, Alignment::Start, 13);
            cell(*content, title, active ? colors.on_accent : colors.text, Alignment::Start, 13, 500);
            cell(*content, value, active ? colors.on_accent : colors.text, Alignment::End, 13);
            take(button->set_content(std::move(content)));
        }
        body->clear();
        if (deliveries.empty())
        {
            arrangement(index);
        }
        else
        {
            delivery(*deliveries[index]);
        }
        if (verbose)
        {
            std::cout << "panel=" << (deliveries.empty() ? "layout" : "input") << " item=" << index + 1 << "/"
                      << count() << " first=" << first + 1 << std::endl;
        }
    }

    void TracePanel::arrangement(size_t index)
    {
        const auto &s = trace.steps[index];
        note(*body, node(s.node), colors.accent, 15);
        if (auto *m = std::get_if<MeasureStep>(&s.data))
        {
            field(*body, colors, "传入约束", pair_text(m->available) + " dp");
            field(*body, colors, "内部约束", pair_text(m->inner) + " dp");
            field(*body, colors, "内容期望", pair_text(m->content) + " dp");
            field(*body, colors, "含外距返回", pair_text(m->desired) + " dp");
            return;
        }
        const auto &a       = std::get<ArrangeStep>(s.data);
        str         measure = "未见测量";
        for (size_t i = index; i > 0; --i)
        {
            auto &prior = trace.steps[i - 1];
            if (prior.node == s.node && std::holds_alternative<MeasureStep>(prior.data))
            {
                measure = std::format("最近测量 {:02}", i);
                break;
            }
        }
        note(*body,
             std::format("父级 #{}    ·    {}    ·    可见宽 {:g} / {:g} dp", s.parent, measure, a.clip.width,
                         a.bounds.width),
             colors.secondary_text, 13);
        auto                 dark = colors.canvas[0] < .5f;
        std::array<Color, 4> inks {
            colors.secondary_text, dark ? Color {1,    .72f, .36f, 1}
                : Color {.69f, .36f, .03f, 1},
                colors.accent,
            dark ? Color {.27f, .85f, .66f, 1}
                : Color {.01f, .46f, .34f, 1}
        };
        auto *diagram = add<Diagram>(*body, {.height = 86.f}, a, inks);
        take(diagram->set_style({.background = colors.surface}));
        const Rect  boxes[]  = {a.inherited_clip, a.slot, a.bounds, a.clip};
        const char *labels[] = {"传入裁剪", "父级槽位", "控件边界", "最终裁剪"};
        for (size_t i = 0; i < 4; ++i)
        {
            auto  r    = boxes[i];
            auto &line = row(*body, {72, 0, 0}, 21);
            cell(line, labels[i], inks[i], Alignment::Start, 13);
            cell(line, std::format("({:g}, {:g})", r.x, r.y), colors.secondary_text, Alignment::End, 13);
            cell(line, pair_text({r.width, r.height}) + " dp", colors.text, Alignment::End, 13);
        }
        if (a.clip.width < a.bounds.width || a.clip.height < a.bounds.height)
        {
            note(*body,
                 std::format("可见范围减少    宽 {:g} dp    高 {:g} dp", a.bounds.width - a.clip.width,
                             a.bounds.height - a.clip.height),
                 colors.accent);
        }
        if (verbose)
        {
            std::cout << std::format("arrange=#{} bounds={:g} clip={:g}", s.node, a.bounds.width, a.clip.width)
                      << std::endl;
        }
    }

    void TracePanel::delivery(const InputTraceRecord &r)
    {
        using K = InputEvent::Kind;
        note(
            *body,
            std::format("路由 {}   /   交付 {}   ·   {}   ·   帧 {}", r.route, r.sequence, input_kind(r.kind), r.frame),
            colors.accent, 15);
        if (r.route < snapshot.records.front().sequence)
        {
            note(*body, "路由起始缺失", colors.info_text);
        }
        note(*body, "原始目标    " + node(r.target), colors.text);
        note(*body, "接收控件    " + node(r.receiver), colors.text);
        auto point = [](Point p)
        {
            return std::format("({:g}, {:g}) dp", p.x + 0.f, p.y + 0.f);
        };
        if ((r.source == InputSource::Mouse || r.source == InputSource::Touch) && r.kind != K::Focus &&
            r.kind != K::Blur)
        {
            field(*body, colors, "窗口坐标", point(r.root_position));
            field(*body, colors, "局部坐标", point(r.position));
        }
        if (r.kind == K::Wheel)
        {
            field(*body, colors, "滚轮位移", point(r.wheel));
        }
        auto state = [&](str key, NodeId InputTraceRecord::*member)
        {
            const auto value = r.*member;
            str        text  = node(value);
            if (&r != snapshot.records.data())
            {
                const auto before = (&r - 1)->*member;
                if (before != value)
                {
                    text = node(before) + " → " + text;
                }
            }
            field(*body, colors, key, text);
        };
        state("进入时焦点", &InputTraceRecord::focused);
        state("指针捕获", &InputTraceRecord::captured);
        field(*body, colors, "所在浮层", node(r.overlay));
        if (r.overlay)
        {
            field(*body, colors, "锚点所属浮层", node(r.parent_overlay));
        }
        auto rect = [](Rect box)
        {
            return std::format("({:g}, {:g})   {:g} × {:g} dp", box.x, box.y, box.width, box.height);
        };
        note(*body, "裁剪路径   /   客户区 dp", colors.accent);
        if (!r.clip_count)
        {
            field(*body, colors, "布局裁剪", "未知");
        }
        for (size_t i = 0; i < r.clip_count; ++i)
        {
            const auto &clip = r.clips[i];
            field(*body, colors, std::format("{} #{}", clip.overlay ? "浮层" : "布局", clip.node), rect(clip.clip));
        }
        if (r.clips_truncated)
        {
            note(*body, "裁剪路径已截断", colors.info_text);
        }
        field(*body, colors, "绘制裁剪", r.paint_clip ? rect(*r.paint_clip) : "未知（未采到）");
        if (r.paint_clip && r.clip_count && r.clips[0].clip.contains(r.root_position) &&
            !r.paint_clip->contains(r.root_position))
        {
            note(*body, "命中点在绘制区域外", colors.accent);
        }
        if (verbose)
        {
            std::cout << std::format("delivery={} route={} target={} receiver={} consumed={} intercepted={}",
                                     r.sequence, r.route, r.target, r.receiver, r.consumed, r.intercepted)
                      << std::endl;
        }
    }
} // namespace StudioUi
