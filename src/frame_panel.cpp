#include "frame_panel.hpp"
#include <cassert>

namespace StudioUi
{
    using namespace StudioLayout;

    namespace
    {
        str time_value(Duration value)
        {
            return std::format("{:.3f}", milliseconds(value));
        }

        float fraction(Duration value, Duration total)
        {
            return total > Duration::zero() ? std::clamp(milliseconds(value) / milliseconds(total), 0., 1.) : 0;
        }

        class StageBar final: public Control
        {
            float share;
            Color ink, track;

        public:
            StageBar(float share, Color ink, Color track): share(share), ink(ink), track(track) {}

            void on_draw(DrawContext &draw) override
            {
                auto size = arranged_size();
                draw.fill({0, 0, size.x, size.y}, track);
                if (share > 0)
                {
                    draw.fill({0, 0, std::max(1.f, size.x * share), size.y}, ink);
                }
            }
        };

        // Zero denotes a flexible text column. All other columns have the same
        // width in the header and each data row, independent of cell content.
        Container &row(Container &parent, std::initializer_list<float> columns, float height = 25)
        {
            auto                  *line = add<Container>(parent, {.height = height, .gap = 6}, Flow::Grid);
            std::vector<GridTrack> tracks;
            for (auto width : columns)
            {
                tracks.push_back(width ? GridTrack::pixels(width) : GridTrack::star());
            }
            take(line->set_grid_columns(std::move(tracks)));
            take(line->set_grid_rows({GridTrack::star()}));
            return *line;
        }

        void cell(Container &line, str text, Color ink, Alignment align = Alignment::Start, float size = 14,
                  int weight = 400)
        {
            auto *value = label(line, std::move(text), ink, size, weight,
                                {.horizontal_alignment = align, .vertical_alignment = Alignment::Center});
            value->set_scroll_on_overflow(true);
        }

        void badge(Container &line, str text, const FluentPalette &colors)
        {
            auto *tag =
                add<InfoBadge>(line, {.horizontal_alignment = Alignment::End, .vertical_alignment = Alignment::Center},
                               std::move(text));
            take(tag->set_palette(colors));
        }

        struct FrameDetails
        {
            Container            &body;
            const FluentPalette  &c;
            const InspectionTree &tree;

            str node(NodeId id) const
            {
                auto *item = find(tree, id);
                return item ? identity(*item) : std::format("#{}", id);
            }

            void section(str title, str unit) const
            {
                auto &line = row(body, {0, 0}, 38);
                cell(line, std::move(title), c.accent, Alignment::Start, 15, 600);
                cell(line, std::move(unit), c.secondary_text, Alignment::End, 13);
            }

            void fields(str name, str value) const
            {
                auto &line = row(body, {115, 0});
                cell(line, std::move(name), c.secondary_text);
                cell(line, std::move(value), c.text, Alignment::End);
            }

            void table_row(std::initializer_list<float> columns, std::initializer_list<str> data, bool header = false,
                           bool numeric = false) const
            {
                auto &line = row(body, columns);
                if (header)
                {
                    take(line.set_style({.background = c.surface}));
                }
                assert(data.size() == columns.size());
                size_t i {};
                for (const auto &value : data)
                {
                    const bool left = i == 0 || (!numeric && columns.begin()[i] == 0);
                    cell(line, value, header ? c.secondary_text : c.text, left ? Alignment::Start : Alignment::End,
                         header ? 13 : 14);
                    ++i;
                }
            }

            void timings(const FrameTraceRecord &f, bool software) const
            {
                const auto &t = f.timings;

                struct Stage
                {
                    const char *name;
                    Duration    time;
                };

                const Stage stages[] = {
                    {"准备",                     t.setup },
                    {"布局",                     t.layout},
                    {"录制",                     t.record},
                    {software ? "光栅" : "提交", t.render},
                    {"呈现",                     t.swap  },
                    {"接纳",                     t.accept}
                };
                auto  peak = std::ranges::max(stages, {}, &Stage::time).time;
                auto &head = row(body, {0, 53, 77}, 31);
                cell(head, "窗口线程", c.accent, Alignment::Start, 15, 600);
                cell(head, "占比", c.secondary_text, Alignment::End, 13);
                cell(head, "耗时 ms", c.secondary_text, Alignment::End, 13);
                for (auto [name, time] : stages)
                {
                    const bool high  = time == peak && time > Duration::zero();
                    auto      &line  = row(body, {40, 0, 53, 77}, 23);
                    auto       ratio = fraction(time, f.duration);
                    auto       ink   = high ? c.accent : c.text;
                    cell(line, name, ink);
                    add<StageBar>(line, {.height = 7, .vertical_alignment = Alignment::Center}, ratio,
                                  high ? c.accent : c.secondary_text, c.pressed);
                    cell(line, f.duration == Duration::zero() ? "—" : std::format("{:.1f}%", ratio * 100),
                         c.secondary_text, Alignment::End, 13);
                    cell(line, time_value(time), ink, Alignment::End, 14, high ? 600 : 400);
                }
                if (!software)
                {
                    fields("GPU 执行时间", "未采集");
                }
            }

            void hotspots(const FrameInvalidations &v) const
            {
                section("单次热点", "主机时间");
                const auto columns = {46.f, 0.f, 54.f, 86.f};
                table_row(columns, {"操作", "控件", "调用", "峰值 ms"}, true);
                auto show = [&](const char *name, const FrameHotspot &h)
                {
                    if (h.calls)
                    {
                        table_row(columns, {name, node(h.node), std::to_string(h.calls), time_value(h.peak)});
                    }
                };
                show("绘制", v.draw);
                show("绑定", v.binding);
                show("测量", v.measure);
                show("排列", v.arrange);
                if (!(v.draw.calls || v.binding.calls || v.measure.calls || v.arrange.calls))
                {
                    label(body, "无调用记录", c.secondary_text, 14);
                }
            }

            void requests(const FrameTraceRecord &f, bool software) const
            {
                const auto &v = f.invalidations;
                section("失效请求", std::format("{} 次", v.count));
                if (v.last)
                {
                    fields("最近请求", node(v.last));
                }
                if (!v.sources.empty())
                {
                    const auto columns = {0.f, 62.f, 62.f};
                    table_row(columns, {std::format("来源 ({})", v.sources.size()), "布局", "重绘"}, true);
                    for (const auto &source : v.sources)
                    {
                        table_row(columns,
                                  {node(source.node), std::to_string(source.layout), std::to_string(source.paint)});
                    }
                }
                if (v.untracked)
                {
                    fields("未分组", std::format("{} 次", v.untracked));
                }
                if (v.count)
                {
                    fields("同帧合并", std::format("{} 次", v.count - 1));
                }
                fields("实际布局", std::format("{} 次", f.layouts));
                if (v.layout)
                {
                    fields("布局请求", node(v.layout));
                }
                if (software)
                {
                    fields("实际重绘", std::format("{} 像素", f.raster_pixels));
                }
                if (v.arranged || f.damage)
                {
                    const auto columns = {76.f, 0.f, 0.f, 0.f, 0.f};
                    table_row(columns, {"区域", "X", "Y", "宽", "高"}, true, true);
                    auto rect = [&](str name, Rect r)
                    {
                        table_row(columns,
                                  {name, std::format("{:g}", r.x), std::format("{:g}", r.y),
                                   std::format("{:g}", r.width), std::format("{:g}", r.height)},
                                  false, true);
                    };
                    if (v.arranged)
                    {
                        rect("排列 dp", *v.arranged);
                    }
                    if (f.damage)
                    {
                        rect("重绘 px", *f.damage);
                    }
                }
            }

            void textures(const FrameTraceSnapshot &sample, size_t index) const
            {
                const auto &r = sample.frames[index].resources;
                section("纹理驻留", std::format("图片 {} B", r.image_bytes));
                const auto columns = {0.f, 68.f, 68.f, 68.f, 68.f};
                table_row(columns, {"类型", "驻留", "创建", "释放", "上传"}, true);
                for (auto &[name, live, d] : frame_textures(sample, index))
                {
                    table_row(columns, {name, std::to_string(live), d ? std::to_string(d->created) : "—",
                                        d ? std::to_string(d->retired) : "—", d ? std::to_string(d->uploaded) : "—"});
                }
            }

            void deliveries(const FrameInputs &inputs) const
            {
                section("提交前输入", inputs.sample ? std::format("{} 条交付", inputs.deliveries) : "追踪不可用");
                if (!inputs.routes.empty())
                {
                    auto route = [&](str event, str target, str receiver, str consumed, str duration, bool header)
                    {
                        auto &line = row(body, {60, 50, 0, 40, 75});
                        if (header)
                        {
                            take(line.set_style({.background = c.surface}));
                        }
                        const auto ink  = header ? c.secondary_text : c.text;
                        const auto size = header ? 13.f : 14.f;
                        cell(line, std::move(event), ink, Alignment::Start, size);
                        cell(line, std::move(target), ink, Alignment::Center, size);
                        cell(line, std::move(receiver), ink, Alignment::Start, size);
                        cell(line, std::move(consumed), ink, Alignment::Center, size);
                        cell(line, std::move(duration), ink, Alignment::End, size);
                    };
                    route("事件", "目标", "接收者", "消费", "耗时 ms", true);
                    for (auto *r : inputs.routes)
                    {
                        const auto *item = find(tree, r->receiver);
                        auto receiver    = item && !item->name.empty() ? std::format("{}  #{}", item->name, item->id)
                                                                       : node(r->receiver);
                        route(input_kind(r->kind), std::format("#{}", r->target), std::move(receiver),
                              r->consumed ? "是" : "否", time_value(r->duration), false);
                    }
                    if (inputs.deliveries > inputs.routes.size())
                    {
                        fields("未展开", std::format("{} 条", inputs.deliveries - inputs.routes.size()));
                    }
                }
                if (inputs.outside)
                {
                    fields("保留帧范围外", std::format("{} 条", inputs.outside));
                }
            }
        };
    } // namespace

    class FrameTimeline final: public Control
    {
    public:
        std::function<void(size_t)> select;
        std::vector<float>          heights;
        size_t                      selected {};
        std::optional<size_t>       hover;
        Color                       highlight;

        void on_draw(DrawContext &draw) override
        {
            if (heights.empty())
            {
                return;
            }
            auto        size  = arranged_size();
            auto        width = size.x / heights.size();
            const auto &s     = draw.style();
            draw.fill({0, size.y / 2, size.x, 1}, s.border);
            for (size_t i = 0; i < heights.size(); ++i)
            {
                const auto h = std::max(2.f, (size.y - 4) * heights[i]);
                auto       x = i * width;
                if (i == selected)
                {
                    draw.fill({x, 0, width, size.y}, highlight);
                    draw.fill({x + width / 2 - 0.5f, 0, 1, size.y}, s.accent);
                }
                else if (hover == i)
                {
                    draw.fill({x, 0, width, size.y}, s.border);
                }
                float w = std::clamp(width - (width > 5 ? 2.f : 1.f), 1.f, 16.f);
                draw.fill({x + (width - w) / 2, size.y - h, w, h}, i == selected ? s.accent : s.foreground);
            }
            const auto marker = std::clamp(width, 6.f, 20.f);
            const auto left   = std::clamp((selected + 0.5f) * width - marker / 2, 0.f, std::max(0.f, size.x - marker));
            draw.fill({left, 0, marker, 3}, s.accent);
        }

        bool on_event(const InputEvent &e) override
        {
            auto                  width = arranged_size().x;
            std::optional<size_t> hit;
            if (!heights.empty() && e.position.x >= 0 && e.position.x < width)
            {
                hit = std::min(heights.size() - 1, size_t(e.position.x * heights.size() / width));
            }
            if (e.kind == InputEvent::Kind::Click && hit)
            {
                select(*hit);
                return true;
            }
            if (e.kind == InputEvent::Kind::PointerLeave || e.kind == InputEvent::Kind::Move)
            {
                if (e.kind == InputEvent::Kind::PointerLeave)
                {
                    hit.reset();
                }
                if (std::exchange(hover, hit) != hit)
                {
                    request_redraw();
                }
            }
            return false;
        }
    };

    FramePanel::FramePanel(Container &details, const FluentPalette &palette, std::function<void(size_t)> select)
        : colors(palette)
    {
        panel = add<Container>(details, {
                                            .padding = {12, 8},
                                            .gap     = 8
        });
        take(panel->set_style({.background = colors.canvas}));
        panel->set_semantics("帧分析", Role::Group);
        overview            = add<Container>(*panel, {.gap = 5});
        timeline            = add<FrameTimeline>(*panel, {.height = 50});
        timeline->select    = std::move(select);
        timeline->highlight = colors.info_surface;
        timeline->set_semantics("按提交顺序选择帧", Role::Group);
        take(timeline->set_style({.foreground = colors.secondary_text,
                                  .background = colors.surface,
                                  .border     = colors.pressed,
                                  .accent     = colors.accent,
                                  .cursor     = Platform::CursorKind::Hand}));
        navigation  = add<Container>(*panel, {.height = 32, .gap = 8}, Flow::Row);
        auto action = [&](str name, auto callback)
        {
            auto *item    = add<Button>(*navigation, {.height = 32, .flex = 1}, name);
            auto  content = std::make_unique<TextBlock>(name);
            take(content->set_layout(
                {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
            take(item->set_content(std::move(content)));
            take(apply_fluent_button(*item, colors, false));
            take(links.add(item->clicked.connect(std::move(callback))));
            return item;
        };
        previous = action("上一帧",
                          [this]
                          {
                              step(-1);
                          });
        slowest  = action("最慢帧",
                          [this]
                          {
                             timeline->select(peak);
                          });
        next     = action("下一帧",
                          [this]
                          {
                          step(1);
                          });
        body     = add<Container>(*panel, {.gap = 0});
        label(*panel, "下方为采集前快照，按 F5 更新", colors.secondary_text, 13);
        hide();
    }

    void FramePanel::hide()
    {
        take(panel->set_visibility(Visibility::Collapsed));
    }

    void FramePanel::step(int direction)
    {
        const auto index = timeline->selected;
        if (direction < 0 && index > 0)
        {
            timeline->select(index - 1);
        }
        else if (direction > 0 && index + 1 < timeline->heights.size())
        {
            timeline->select(index + 1);
        }
    }

    size_t FramePanel::load(const FrameTraceSnapshot &sample, const InputTraceSnapshot *input)
    {
        overview->clear();
        const auto count = sample.frames.size();
        stats            = frame_stats(sample);
        peak             = slowest_frame(sample);
        auto &header     = row(*overview, {0, 80, 86, 76}, 26);
        cell(header, "帧分析", colors.text, Alignment::Start, 16, 600);
        cell(header, std::format("{} 帧", count), colors.secondary_text, Alignment::End);
        cell(header, std::format("{:.2f} s", milliseconds(sample.elapsed) / 1000), colors.secondary_text,
             Alignment::End);
        badge(header,
              sample.renderer == RenderApi::Software ? "软件"
              : sample.renderer == RenderApi::Vulkan ? "Vulkan"
                                                     : "OpenGL",
              colors);
        const auto inputs = frame_inputs(sample, peak, input);
        if (sample.dropped || (inputs.sample && inputs.sample->dropped))
        {
            auto &warning = row(*overview, {0, 0});
            cell(warning, sample.dropped ? std::format("丢失 {} 帧", sample.dropped) : "输入不完整", colors.accent);
            if (inputs.sample && inputs.sample->dropped)
            {
                cell(warning, std::format("丢失 {} 条输入", inputs.sample->dropped), colors.accent, Alignment::End);
            }
        }
        timeline->hover.reset();
        timeline->selected = peak;
        timeline->heights.clear();
        for (const auto &frame : sample.frames)
        {
            timeline->heights.push_back(fraction(frame.duration, stats.maximum));
        }
        const auto visibility = count > 1 ? Visibility::Visible : Visibility::Collapsed;
        take(timeline->set_visibility(visibility));
        take(navigation->set_visibility(visibility));
        if (!count)
        {
            label(*overview, "采集期间没有成功提交帧", colors.text);
            label(*overview, inputs.sample ? std::format("未关联输入  {} 条", inputs.outside) : "输入追踪不可用",
                  colors.secondary_text, 14);
            return peak;
        }
        auto &metrics = row(*overview, {0, 0, 0}, 50);
        auto  metric  = [&](str name, Duration time, Color ink)
        {
            auto *box = add<Container>(metrics, {
                                                    .padding = {9, 4},
                                                    .gap     = 1
            });
            take(box->set_style({.background = colors.surface}));
            label(*box, std::move(name), colors.secondary_text, 13);
            label(*box, time_value(time), ink, 18, 600);
        };
        metric("P50  ms", stats.p50, colors.text);
        metric("P95  ms", stats.p95, colors.text);
        metric("最慢  ms", stats.maximum, colors.accent);
        return peak;
    }

    void FramePanel::show(const FrameTraceSnapshot &sample, const InspectionTree &tree, size_t index,
                          const InputTraceSnapshot *input)
    {
        body->clear();
        take(panel->set_visibility(Visibility::Visible));
        if (sample.frames.empty())
        {
            return;
        }
        timeline->selected = index;
        timeline->request_redraw();
        take(previous->set_enabled(index > 0));
        take(next->set_enabled(index + 1 < sample.frames.size()));
        take(slowest->set_enabled(index != peak));
        const auto &f    = sample.frames[index];
        auto       &line = row(*body, {0, 60, 112, 82}, 35);
        cell(line, std::format("帧 #{}", f.submitted), colors.text, Alignment::Start, 16, 600);
        if (f.duration == stats.maximum)
        {
            badge(line, "最慢", colors);
        }
        else
        {
            cell(line, "", colors.text);
        }
        cell(line, time_value(f.duration) + " ms", colors.accent, Alignment::End, 16, 600);
        cell(line, std::format("{} / {}", index + 1, sample.frames.size()), colors.secondary_text, Alignment::End, 13);
        FrameDetails view {*body, colors, tree};
        const bool   software = sample.renderer == RenderApi::Software;
        view.timings(f, software);
        view.hotspots(f.invalidations);
        view.requests(f, software);
        if (!software)
        {
            view.textures(sample, index);
        }
        view.deliveries(frame_inputs(sample, index, input));
        if (stats.frequent_last)
        {
            view.section("采集汇总", "按最后请求统计");
            view.fields("最常见控件", view.node(stats.frequent_last));
            view.fields("涉及帧数", std::to_string(stats.last_frames));
            if (software)
            {
                view.fields("其中零重绘", std::format("{} 帧", stats.unchanged));
            }
        }
    }
} // namespace StudioUi
