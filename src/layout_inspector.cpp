#include "workbench.hpp"
#include "layout_inspector.hpp"
#include <libsimple/native_gui/selection.hpp>
#include <charconv>
#include <sstream>
#include <cmath>
#include <format>

namespace StudioProject
{
    using namespace StudioUi;
    using namespace std::chrono_literals;

    static str choice(const ComboBox &box)
    {
        return box.selection().empty() ? str {} : box.selection().front().key;
    }

    // This inspector operates only on the built-in, script-free design worker.
    // Direct layout properties do not expose style winners: verify the literal
    // against accepted values, and leave absent/unknown/program-owned values read-only.
    static bool verified_layout_literal(const UiSourceBuffer &doc, size_t node, const DiagnosticNode &live,
                                        const str &name)
    {
        const auto src = doc.snapshot();
        if (!src || !live.measured || live.measured->partial || node == 0 || node > src->nodes.size() ||
            live.origin.source_digest != src->digest ||
            live.origin.source_begin != src->nodes[node - 1].declaration.begin)
        {
            return false;
        }
        if (std::ranges::any_of(live.bindings,
                                [&](const auto &binding)
                                {
                                    return binding.property == name && binding.local_binding.value_or(true);
                                }))
        {
            return false;
        }
        const auto types        = TypeDB::instance().snapshot();
        auto       declarations = doc.property_declarations(types, doc.revision(), node, name);
        if (!declarations || declarations->size() != 1)
        {
            return false;
        }
        auto value = doc.read_literal(types, doc.revision(), node, name);
        if (!value)
        {
            return false;
        }
        const auto &layout = live.measured->declaration;
        return name == "Gap" ? value->value<float>() == layout.gap
                             : value->value<Thickness>() == (name == "Margin" ? layout.margin : layout.padding);
    }

    void Workbench::show_layout_inspector()
    {
        if (!layout_inspector)
        {
            layout_inspector = std::make_unique<LayoutInspector>();
            auto &ui         = *layout_inspector;
            ui.dialog        = add<FormFlyout>(*body, {});
            take(ui.dialog->set_title("布局诊断 · 盒模型"));
            take(ui.dialog->set_automation_id("LayoutInspector"));
            take(ui.dialog->set_apply_text("关闭"));
            take(ui.dialog->set_cancel_text("返回画布"));
            take(ui.dialog->set_layout({.width = 820, .padding = 20, .max_height = 760}));
            take(ui.dialog->set_style({.foreground = colors.text,
                                       .background = colors.surface,
                                       .border     = colors.border,
                                       .accent     = colors.accent,
                                       .font_size  = 14}));
            take(ui.dialog->set_options(
                {.mode = OverlayMode::Popup, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            auto &content = ui.dialog->body();
            take(content.set_automation_id("LayoutInspectorBody"));
            take(content.set_vertical_scrollbar(ScrollBarVisibility::Visible));
            auto layout = content.layout();
            layout.gap  = 8;
            take(content.set_layout(layout));
            const auto editor_style = [&](TextBox &field)
            {
                take(field.set_style({.foreground   = colors.text,
                                      .background   = colors.canvas,
                                      .border       = colors.border,
                                      .accent       = colors.accent,
                                      .font_size    = 14,
                                      .border_width = 1}));
                take(field.set_corner_radius(4));
                take(field.set_condition_style(VisualState::Hover, {.border = colors.secondary_text}));
                take(field.set_condition_style(VisualState::Focused, {.border = colors.focus}));
                take(field.set_condition_style(VisualState::Disabled, {.foreground = colors.disabled_text,
                                                                       .background = colors.disabled_surface,
                                                                       .border     = colors.border}));
            };
            ui.summary = add<TextBlock>(content, {});
            ui.summary->set_wrap(true);
            take(ui.summary->set_automation_id("LayoutBoxSummary"));
            take(ui.summary->set_style({.foreground = colors.secondary_text, .font_size = 13}));
            auto *margin_box = add<Container>(content, {.padding = 8, .gap = 4});
            take(margin_box->set_style({.background = colors.canvas, .border = colors.border, .border_width = 1}));
            ui.margin_label   = label(*margin_box, "Margin · 外边距", colors.secondary_text);
            auto *padding_box = add<Container>(*margin_box, {.padding = 8, .gap = 4});
            take(padding_box->set_style({.background = colors.surface, .border = colors.border, .border_width = 1}));
            ui.padding_label  = label(*padding_box, "Padding · 内边距", colors.secondary_text);
            auto *content_box = add<Container>(*padding_box, {.padding = 6});
            take(content_box->set_style({.background = colors.canvas}));
            ui.content_label = label(*content_box, "内容 · 示意图，非比例", colors.text);
            auto *selectors  = add<Container>(content, {.gap = 8}, Flow::Row);
            ui.property      = add<ComboBox>(*selectors, {
                                                             .height  = 34,
                                                             .padding = {10, 6},
                                                             .flex    = 1
            });
            editor_style(*ui.property);
            take(ui.property->set_automation_id("LayoutBoxProperty"));
            take(ui.property->set_options({
                .entries = {{"Padding", str("Padding"), "内边距 Padding"},
                            {"Margin", str("Margin"), "外边距 Margin"}}
            }));
            take(ui.property->set_selection({
                {"Padding", str("Padding")}
            }));
            ui.link = add<ComboBox>(*selectors, {
                                                    .height  = 34,
                                                    .padding = {10, 6},
                                                    .flex    = 1
            });
            editor_style(*ui.link);
            take(ui.link->set_automation_id("LayoutBoxLink"));
            take(ui.link->set_options({
                .entries = {{"single", str("single"), "逐边"},
                            {"horizontal", str("horizontal"), "水平成对（最后编辑边）"},
                            {"vertical", str("vertical"), "垂直成对（最后编辑边）"},
                            {"all", str("all"), "四边（最后编辑边）"}}
            }));
            take(ui.link->set_selection({
                {"single", str("single")}
            }));
            auto *edges = add<Container>(content, {.gap = 8}, Flow::Grid);
            take(edges->set_grid_columns(
                {GridTrack::star(), GridTrack::star(), GridTrack::star(), GridTrack::star(), GridTrack::star()}));
            for (size_t i = 0; i < 5; ++i)
            {
                auto *cell = add<Container>(*edges, {.gap = 3, .column = unsigned(i)});
                label(*cell, i < 4 ? std::array<str, 4> {"左 dp", "上 dp", "右 dp", "下 dp"}[i] : "间距 dp",
                      colors.secondary_text);
                auto *field = add<TextBox>(*cell, {
                                                      .height  = 32,
                                                      .padding = {8, 4}
                });
                editor_style(*field);
                take(field->set_automation_id(i < 4 ? "BoxEdge" + std::to_string(i) : "BoxGap"));
                if (i < 4)
                {
                    ui.edges[i] = field;
                    take(links.add(field->changed.connect(
                        [this, i](const auto &)
                        {
                            if (!layout_inspector->populating)
                            {
                                layout_inspector->driver = i;
                            }
                        })));
                }
                else
                {
                    ui.gap = field;
                }
            }
            auto      *actions = add<Container>(content, {.gap = 8}, Flow::Wrap);
            const auto button  = [&](const str &name, const str &id, auto callback)
            {
                auto *value = add<Button>(*actions,
                                          {
                                              .height  = 32,
                                              .padding = {10, 4}
                },
                                          name);
                take(value->set_automation_id(id));
                take(apply_fluent_button(*value, colors, id == "ApplyLayoutBox"));
                take(value->set_corner_radius(4));
                take(links.add(value->clicked.connect(callback)));
                return value;
            };
            ui.apply     = button("应用盒模型", "ApplyLayoutBox",
                                  [this]
                                  {
                                  edit_layout_box(false);
                                  });
            ui.apply_gap = button("仅应用间距", "ApplyLayoutGap",
                                  [this]
                                  {
                                      edit_layout_box(false, true);
                                  });
            ui.reset     = button("重置本地值", "ResetLayoutBox",
                                  [this]
                                  {
                                  edit_layout_box(true);
                                  });
            button("刷新诊断", "RefreshLayoutInspector",
                   [this]
                   {
                       refresh_layout_inspector(true);
                   });
            button("定位源码", "LocateLayoutSource",
                   [this]
                   {
                       if (layout_inspector && mounted.contains(design_node))
                       {
                           locate_layout_node(mounted.at(design_node), true);
                       }
                   });
            ui.status = add<TextBlock>(content, {});
            ui.status->set_wrap(true);
            take(ui.status->set_automation_id("LayoutEditStatus"));
            label(content, "本帧布局问题 · 信息不等同于业务错误", colors.secondary_text);
            ui.issues = add<ListBox>(content, {.height = 110});
            take(ui.issues->set_automation_id("LayoutIssues"));
            take(ui.issues->set_text_field(1));
            ui.evidence = add<TextArea>(content, {.height = 150, .padding = 8});
            editor_style(*ui.evidence);
            take(ui.evidence->set_read_only(true));
            take(ui.evidence->set_automation_id("LayoutConstraintEvidence"));
            label(content, "父级链（选择即可定位约束来源）", colors.secondary_text);
            ui.ancestors = add<ListBox>(content, {.height = 72});
            take(ui.ancestors->set_automation_id("LayoutAncestors"));
            take(ui.ancestors->set_text_field(1));
            label(content, "约束声明（选择直接跳转属性）", colors.secondary_text);
            ui.constraints = add<ListBox>(content, {.height = 96});
            take(ui.constraints->set_automation_id("LayoutConstraintSources"));
            take(ui.constraints->set_text_field(1));
            take(links.add(ui.constraints->activated.connect(
                [this](const str &key)
                {
                    auto &ui = *layout_inspector;
                    if (!current_design() || !canvas_ready || canvas_running() || !preview || preview->stale ||
                        preview->frame != ui.frame || preview->texture_serial != ui.submitted || !active ||
                        *active != ui.file || design_node != ui.node || !mounted.contains(ui.node) ||
                        mounted.at(ui.node) != ui.live ||
                        index.files[*active].session.document()->revision() != ui.revision)
                    {
                        note("约束凭据已变化，请刷新");
                        return;
                    }
                    const auto row = std::stoul(key);
                    if (row >= ui.origins.size())
                    {
                        return;
                    }
                    const auto [file, range] = ui.origins[row];
                    const auto source        = ui.frame->sources.find(index.files[file].name);
                    if (source == ui.frame->sources.end() ||
                        index.files[file].session.document()->snapshot()->digest != source->second)
                    {
                        note("来源版本已变化");
                        return;
                    }
                    ui.dialog->close();
                    open(file, range, true);
                })));
            take(links.add(ui.ancestors->activated.connect(
                [this](const str &key)
                {
                    auto      &ui  = *layout_inspector;
                    const auto row = std::stoul(key);
                    if (row < ui.parents.size())
                    {
                        locate_layout_node(ui.parents[row]);
                    }
                })));
            take(links.add(ui.issues->activated.connect(
                [this](const str &key)
                {
                    auto      &ui  = *layout_inspector;
                    const auto row = std::stoul(key);
                    if (row < ui.problems.size())
                    {
                        locate_layout_node(ui.problems[row].node);
                    }
                })));
            take(links.add(ui.property->selection_changed.connect(
                [this](const auto &)
                {
                    refresh_layout_inspector(true);
                })));
            take(links.add(ui.dialog->submit_requested.connect(
                [this](u64 request)
                {
                    take(layout_inspector->dialog->complete(request, ""));
                })));
        }
        refresh_layout_inspector(true);
        layout_inspector->dialog->body().set_scroll({0, 0});
        take(layout_inspector->dialog->open_from(*popup_anchor));
    }

    void Workbench::locate_layout_node(NodeId live, bool source)
    {
        if (!layout_inspector || !current_design() || canvas_running() || !preview || !preview->frame ||
            preview->stale || layout_inspector->frame != preview->frame || !canvas_ready ||
            preview->texture_serial != preview->frame->submitted || design_node != layout_inspector->node || !active ||
            *active != layout_inspector->file || !mounted.contains(design_node) ||
            mounted.at(design_node) != layout_inspector->live)
        {
            note("布局凭据已变化，请刷新诊断");
            return;
        }
        const auto found = std::ranges::find(preview->frame->nodes, live,
                                             [](const auto &n)
                                             {
                                                 return n.view.id;
                                             });
        if (found == preview->frame->nodes.end())
        {
            return;
        }
        const auto &origin = found->view.origin;
        auto        file   = std::ranges::find(index.files, origin.source.file, &File::name);
        if (file == index.files.end() || !file->present())
        {
            note("当前实例来源未知");
            return;
        }
        const auto snapshot = file->session.document()->snapshot();
        if (!snapshot || snapshot->digest != origin.source_digest)
        {
            note("来源版本已变化");
            return;
        }
        const auto node = std::ranges::find(snapshot->nodes, origin.source_begin,
                                            [](const auto &n)
                                            {
                                                return n.declaration.begin;
                                            });
        if (node == snapshot->nodes.end())
        {
            return;
        }
        const auto id = size_t(file - index.files.begin());
        layout_inspector->dialog->close();
        open(id, source ? std::optional(node->type_range) : std::nullopt, source);
        if (id == active)
        {
            pick_design(node->id);
        }
        if (source)
        {
            open(id, node->type_range, true);
        }
    }

    void Workbench::refresh_layout_inspector(bool force)
    {
        if (!layout_inspector || (!force && !layout_inspector->dialog->is_open()))
        {
            return;
        }
        auto &ui = *layout_inspector;
        if (!force && SteadyClock::now() - ui.refreshed < 500ms)
        {
            return;
        }
        ui.refreshed       = SteadyClock::now();
        auto        layout = ui.dialog->layout();
        const float width  = std::min(820.f, window.statistics().size.x - 32);
        if (layout.width != width)
        {
            layout.width = width;
            take(ui.dialog->set_layout(layout));
        }
        if (ui.pending_request && (!preview || ui.pending_session != preview->snapshot))
        {
            ui.pending_request = 0;
            ui.pending_session.clear();
            take(ui.status->set_text("预览会话已更换，待验证修改未接纳"));
        }
        if (preview && preview->texture_serial && preview->texture_info.is_object() &&
            !preview->texture_info.value("layout_exact", false))
        {
            take(ui.summary->set_text("软件画布暂不提供精确同帧布局诊断；普通预览可继续使用"));
            take(ui.apply->set_enabled(false));
            take(ui.reset->set_enabled(false));
            take(ui.apply_gap->set_enabled(false));
            ui.frame.reset();
            return;
        }
        if (!current_design() || !active || !preview || !preview->frame || !canvas_ready || preview->stale ||
            preview->texture_serial != preview->frame->submitted || canvas_running() || !mounted.contains(design_node))
        {
            take(ui.summary->set_text("等待当前成功画布；旧帧、运行态或未知实例只读"));
            take(ui.apply->set_enabled(false));
            take(ui.reset->set_enabled(false));
            take(ui.apply_gap->set_enabled(false));
            return;
        }
        const auto &frame = *preview->frame;
        const auto  live  = mounted.at(design_node);
        const auto  found = std::ranges::find(frame.nodes, live,
                                              [](const auto &n)
                                              {
                                                 return n.view.id;
                                              });
        if (found == frame.nodes.end() || !found->view.measured || found->view.measured->submitted != frame.submitted)
        {
            take(ui.summary->set_text("当前帧没有该控件的被动测量证据"));
            take(ui.apply->set_enabled(false));
            take(ui.reset->set_enabled(false));
            take(ui.apply_gap->set_enabled(false));
            return;
        }
        const bool changed = force || ui.node != design_node || ui.file != *active ||
                             ui.revision != index.files[*active].session.document()->revision();
        ui.frame           = preview->frame;
        ui.submitted       = frame.submitted;
        ui.file            = *active;
        ui.node            = design_node;
        ui.live            = live;
        ui.revision        = index.files[*active].session.document()->revision();
        DiagnosticSnapshot snapshot;
        snapshot.window                  = frame.window;
        snapshot.scene                   = frame.scene;
        snapshot.layout_evidence_partial = frame.layout_partial;
        snapshot.frame.submitted         = frame.submitted;
        for (const auto &item : frame.nodes)
        {
            snapshot.nodes.push_back(item.view);
        }
        auto analysis = analyze_layout(snapshot);
        ui.problems   = std::move(analysis.issues);
        const auto &n = found->view;
        const auto &e = *n.measured;
        take(ui.summary->set_text(
            std::format("{} {} · 帧 {} · 边框 {:.1f} × {:.1f} dp · 内容 {:.1f} × {:.1f} dp · {}{}", n.origin.type,
                        n.origin.name, frame.submitted, n.bounds.width, n.bounds.height, e.content_box.width,
                        e.content_box.height, choice(*ui.property), analysis.partial ? " · 部分证据未知" : "")));
        if (changed)
        {
            ui.populating = true;
            ui.driver.reset();
            const auto       value = choice(*ui.property) == "Margin" ? e.declaration.margin : e.declaration.padding;
            const std::array values {value.left, value.top, value.right, value.bottom};
            for (size_t i = 0; i < 4; ++i)
            {
                take(ui.edges[i]->set_text(std::format("{}", values[i])));
            }
            take(ui.gap->set_text(std::format("{}", e.declaration.gap)));
            ui.populating = false;
        }
        str              text;
        std::vector<str> parents;
        ui.parents.clear();
        ui.origins.clear();
        std::vector<str> constraints;
        const auto      *current = &n;
        for (size_t depth = 0; current && depth < 128; ++depth)
        {
            const auto &d = *current;
            parents.push_back(d.origin.type + " " + d.origin.name);
            ui.parents.push_back(d.id);
            if (d.measured)
            {
                const auto &m = *d.measured;
                const auto &l = m.declaration;
                text += std::format("{} {}：槽 {:.1f}×{:.1f}，内容限制 {:.1f}×{:.1f}，内容期望 {:.1f}×{:.1f} dp\n",
                                    d.origin.type, d.origin.name, m.slot.width, m.slot.height, m.inner.x, m.inner.y,
                                    m.content.x, m.content.y);
                text += std::format("  固定 {}×{}，min {:.1f}×{:.1f}，max {}×{}，gap {:.1f}，flex {:.1f}\n",
                                    l.width ? std::format("{:g}", *l.width) : "Auto",
                                    l.height ? std::format("{:g}", *l.height) : "Auto", l.min_width, l.min_height,
                                    l.max_width ? std::format("{:g}", *l.max_width) : "Auto",
                                    l.max_height ? std::format("{:g}", *l.max_height) : "Auto", l.gap, l.flex);
                text += std::format("  Flow {}，对齐 H{} V{}，Grid 列 {} 跨 {} / 行 {} 跨 {}\n",
                                    m.flow ? std::to_string(int(*m.flow)) : "非容器", int(l.horizontal_alignment),
                                    int(l.vertical_alignment), l.column.value_or(0), l.column_span, l.row.value_or(0),
                                    l.row_span);
                for (size_t i = 0; i < m.rows.size(); ++i)
                {
                    text += std::format("  Grid行 {}：实高 {:.1f} dp\n", i, m.rows[i].height);
                }
                for (size_t i = 0; i < m.columns.size(); ++i)
                {
                    text += std::format("  Grid列 {}：实宽 {:.1f} dp\n", i, m.columns[i].width);
                }
            }
            for (const auto &p : d.properties)
            {
                if (p.name == "Width" || p.name == "MinWidth" || p.name == "MaxWidth" || p.name == "ColumnSpec" ||
                    p.name == "RowSpec" || p.name == "Padding" || p.name == "Margin" || p.name == "Gap")
                {
                    const auto source_file = std::ranges::find(index.files, p.declaration.file, &File::name);
                    if (source_file != index.files.end() && p.declaration.line && p.declaration.column)
                    {
                        auto      &doc    = *source_file->session.document();
                        const auto source = frame.sources.find(source_file->name);
                        if (source != frame.sources.end() && doc.snapshot()->digest == source->second)
                        {
                            size_t start = 0;
                            for (u32 line = 1; line < p.declaration.line && start != str::npos; ++line)
                            {
                                start = doc.text().find('\n', start);
                                if (start != str::npos)
                                {
                                    ++start;
                                }
                            }
                            if (start != str::npos)
                            {
                                const auto begin = start + p.declaration.column - 1;
                                if (begin < doc.text().size() && doc.text().compare(begin, p.name.size(), p.name) == 0)
                                {
                                    constraints.push_back(d.origin.name + " · " + p.name + " · " + source_file->name +
                                                          ":" + std::to_string(p.declaration.line));
                                    ui.origins.emplace_back(size_t(source_file - index.files.begin()),
                                                            UiSourceRange {begin, begin + p.name.size()});
                                }
                            }
                        }
                    }
                    text += std::format("  {} {} 来源 {}:{}:{}\n", p.name,
                                        p.winner ? p.kind == UiPropertyKind::Direct ? "直接声明" : "胜出" : "声明",
                                        p.declaration.file, p.declaration.line, p.declaration.column);
                }
            }
            const auto parent = std::ranges::find(frame.nodes, d.parent,
                                                  [](const auto &x)
                                                  {
                                                      return x.view.id;
                                                  });
            current           = parent == frame.nodes.end() ? nullptr : &parent->view;
        }
        if (ui.evidence_text != text)
        {
            take(ui.evidence->set_text(text));
            ui.evidence_text = text;
        }
        if (ui.parent_rows != parents)
        {
            populate(*ui.ancestors, parents);
            ui.parent_rows = parents;
        }
        if (ui.constraint_rows != constraints)
        {
            populate(*ui.constraints, constraints);
            ui.constraint_rows = constraints;
        }
        std::vector<str> problems;
        for (const auto &problem : ui.problems)
        {
            const auto item = std::ranges::find(frame.nodes, problem.node,
                                                [](const auto &x)
                                                {
                                                    return x.view.id;
                                                });
            problems.push_back((problem.warning ? "⚠ " : "· ") +
                               (item == frame.nodes.end() ? str {} : item->view.origin.name + " · ") + problem.detail);
        }
        if (ui.issue_rows != problems)
        {
            populate(*ui.issues, problems);
            ui.issue_rows = problems;
        }
        const auto fields    = common_properties(*index.files[*active].session.document(), std::array {design_node});
        const auto field     = std::ranges::find(fields, choice(*ui.property), &SelectionProperty::name);
        auto      &doc       = *index.files[*active].session.document();
        const bool writable  = field != fields.end() && !field->locked &&
                               verified_layout_literal(doc, design_node, n, choice(*ui.property)) &&
                               index.files[*active].session.path() && !window.has_text_composition();
        const auto gap_field = std::ranges::find(fields, str("Gap"), &SelectionProperty::name);
        take(ui.apply_gap->set_enabled(
            gap_field != fields.end() && !gap_field->locked && index.files[*active].session.path() &&
            verified_layout_literal(doc, design_node, n, "Gap") && !window.has_text_composition()));
        const auto edge_text = [](Thickness v)
        {
            return std::format("左 {:g} · 上 {:g} · 右 {:g} · 下 {:g} dp", v.left, v.top, v.right, v.bottom);
        };
        take(ui.margin_label->set_text("Margin · " + edge_text(e.declaration.margin)));
        take(ui.padding_label->set_text("Padding · " + edge_text(e.declaration.padding)));
        take(ui.content_label->set_text(
            std::format("内容 {:.1f} × {:.1f} dp · 非比例示意", e.content_box.width, e.content_box.height)));
        take(ui.apply->set_enabled(writable));
        take(ui.reset->set_enabled(writable));
        if (changed)
        {
            take(ui.status->set_text(writable ? "本地字面量已核实；未改的边沿保留，Gap 单独应用"
                                              : "绑定、无本地字面量或来源未核实：只读，请定位源码"));
        }
    }

    void Workbench::edit_layout_box(bool reset, bool gap_only)
    {
        auto &ui = *layout_inspector;
        if (!current_design() || !active || *active != ui.file || design_node != ui.node ||
            !mounted.contains(design_node) || mounted.at(design_node) != ui.live || !canvas_ready || !preview ||
            preview->stale || !preview->ready || preview->in_flight || preview->edit || preview->frame != ui.frame ||
            preview->texture_serial != ui.submitted || canvas_running() || window.has_text_composition() ||
            candidate_saving())
        {
            take(ui.status->set_text("文档、帧或输入状态已变化，请刷新"));
            return;
        }
        auto &file = index.files[*active];
        if (!file.session.path() || file.session.document()->revision() != ui.revision)
        {
            take(ui.status->set_text("源码版本已变化"));
            return;
        }
        const auto fields = common_properties(*file.session.document(), std::array {ui.node});
        const auto name   = gap_only ? str("Gap") : choice(*ui.property);
        const auto field  = std::ranges::find(fields, name, &SelectionProperty::name);
        const auto live   = std::ranges::find(ui.frame->nodes, mounted.at(ui.node),
                                              [](const auto &n)
                                              {
                                                return n.view.id;
                                              });
        if (field == fields.end() || field->locked || live == ui.frame->nodes.end() ||
            !verified_layout_literal(*file.session.document(), ui.node, live->view, name))
        {
            take(ui.status->set_text("属性绑定或来源未知，只读"));
            return;
        }
        auto candidate = projection->candidate(file);
        if (!candidate)
        {
            return;
        }
        const auto           initial = choice(*ui.property) == "Margin" ? live->view.measured->declaration.margin
                                                                        : live->view.measured->declaration.padding;
        std::array<float, 4> values {initial.left, initial.top, initial.right, initial.bottom};
        if (!reset && !gap_only)
        {
            if (!ui.driver)
            {
                take(ui.status->set_text("没有修改任何边"));
                return;
            }
            for (const size_t i : std::array {*ui.driver})
            {
                const auto &text   = ui.edges[i]->buffer().text();
                const auto  parsed = std::from_chars(text.data(), text.data() + text.size(), values[i]);
                if (parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size() || !std::isfinite(values[i]) ||
                    values[i] < 0)
                {
                    take(ui.status->set_text(
                        std::format("{}边需要有限非负dp数字", std::array<str, 4> {"左", "上", "右", "下"}[i])));
                    return;
                }
            }
        }
        const auto mode = choice(*ui.link);
        Status     status;
        if (!gap_only)
        {
            status = change_box(**candidate, (*candidate)->revision(), ui.node, name, values,
                                mode == "horizontal" ? BoxLink::Horizontal
                                : mode == "vertical" ? BoxLink::Vertical
                                : mode == "all"      ? BoxLink::All
                                                     : BoxLink::Single,
                                reset, ui.driver.value_or(0));
        }
        if (!status)
        {
            take(ui.status->set_text(status.error().message));
            return;
        }
        if (gap_only)
        {
            float       gap {};
            const auto &text   = ui.gap->buffer().text();
            const auto  parsed = std::from_chars(text.data(), text.data() + text.size(), gap);
            if (parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size() || !std::isfinite(gap) || gap < 0)
            {
                take(ui.status->set_text("间距需要有限非负dp数字"));
                return;
            }
            if (gap == live->view.measured->declaration.gap)
            {
                take(ui.status->set_text("间距未变化，未建立历史"));
                return;
            }
            status = change_literals(**candidate, (*candidate)->revision(), std::array {ui.node}, "Gap",
                                     std::format("{}", gap));
            if (!status)
            {
                take(ui.status->set_text(status.error().message));
                return;
            }
        }
        if ((*candidate)->text() == file.session.document()->text())
        {
            take(ui.status->set_text("数值未变化，未建立历史"));
            return;
        }
        commit_design((*candidate)->text(), ui.node);
        if (preview && preview->edit)
        {
            ui.pending_request = preview->edit->request;
            ui.pending_session = preview->snapshot;
            take(ui.status->set_text("正在验证修改；通过后接纳草稿"));
        }
        else if (file.session.document()->revision() != ui.revision)
        {
            take(ui.status->set_text("已接纳本地草稿；Ctrl+Z可撤销"));
        }
        else
        {
            take(ui.status->set_text("当前状态未接纳修改，请刷新"));
        }
    }
} // namespace StudioProject
