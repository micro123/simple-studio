#include "workbench.hpp"
#include "canvas_protocol.hpp"
#include <algorithm>
#include <cmath>

namespace StudioProject
{
    using namespace StudioUi;

    void Workbench::set_visual_region()
    {
        if (!current_design() || !canvas_ready || selected.empty() || canvas_running())
        {
            return;
        }
        auto         source = index.files[*active].session.document()->snapshot();
        VisualRegion region {
            index.files[*active].name,
            source->digest,
            index.files[*active].session.document()->revision(),
            {source->text.size(), 0},
            {}
        };
        bool first = true;
        for (auto id : selected)
        {
            const auto &node = source->nodes.at(id - 1);
            if (!mounted.contains(id) || node.dynamic || canvas_blocked.contains(id))
            {
                note("请选择可唯一定位的源码控件；重复实例请先定位模板定义");
                return;
            }
            region.source.begin = std::min(region.source.begin, node.declaration.begin);
            region.source.end   = std::max(region.source.end, node.declaration.end);
            const auto *live    = canvas_node(mounted.at(id));
            if (!live)
            {
                return;
            }
            auto r = live->view.bounds;
            if (first)
            {
                region.bounds = r;
                first         = false;
            }
            else
            {
                const auto x = std::min(region.bounds.x, r.x), y = std::min(region.bounds.y, r.y);
                region.bounds = {x, y, std::max(region.bounds.x + region.bounds.width, r.x + r.width) - x,
                                 std::max(region.bounds.y + region.bounds.height, r.y + r.height) - y};
            }
        }
        visual_region = std::move(region);
        note(
            "视觉检查范围已限定：首尾选中元素及其间源码；其他文件和范围外修改将被拒绝。使用“附带当前画布”才发送截图。");
        show_layout_inspector();
    }

    void Workbench::setup_design_experience(Container &grid)
    {
        selection_path = add<BreadcrumbBar>(grid, {.height = 32, .row = 3, .column = 0});
        take(selection_path->set_automation_id("CanvasSelectionPath"));
        take(selection_path->set_style({
            .foreground = colors.secondary_text,
            .border     = Color {0, 0, 0, 0},
            .font_size  = 12
        }));
        take(selection_path->set_overflow_background(colors.surface));
        take(selection_path->set_overflow_foreground(colors.text));
        take(links.add(selection_path->item_invoked.connect(
            [this](const str &key)
            {
                pending.push_back(
                    [this, key]
                    {
                        if (!current_design())
                        {
                            return;
                        }
                        auto       src    = index.files[*active].session.document()->snapshot();
                        const auto prefix = std::format("{}:{}:", *active, design_revision);
                        if (!key.starts_with(prefix))
                        {
                            note("选区已变化，请重新选择");
                            return;
                        }
                        if (key.ends_with(":file") || key.ends_with(":component"))
                        {
                            const auto name = src->nodes.at(design_node - 1).component;
                            auto       c    = std::ranges::find(src->components, name, &UiSourceComponent::name);
                            if (c != src->components.end())
                            {
                                open(*active, c->declaration, true);
                            }
                            return;
                        }
                        for (const auto &node : src->nodes)
                        {
                            if (key == std::format("{}:{}:{}", *active, design_revision, node.id))
                            {
                                pick_design(node.id);
                                return;
                            }
                        }
                        note("选区已变化，请重新选择");
                    });
            })));
        inline_anchor = add<Control>(grid, {.width                = 1,
                                            .height               = 1,
                                            .horizontal_alignment = Alignment::Start,
                                            .vertical_alignment   = Alignment::Start,
                                            .row                  = 2,
                                            .column               = 0});
        take(inline_anchor->set_hit_test_visible(false));
        inline_popup                    = add<Popup>(*body, {.width = 340, .padding = 12, .max_width = 480});
        auto popup_options              = inline_popup->options();
        popup_options.dismiss_on_escape = false; // TextArea handles IME cancellation before editor cancellation.
        take(inline_popup->set_options(popup_options));
        take(inline_popup->set_automation_id("CanvasTextEditor"));
        take(inline_popup->set_style(
            {.foreground = colors.text, .background = colors.surface, .border = colors.border}));
        inline_text = add<TextArea>(inline_popup->body(), {.height = 110, .padding = 8});
        take(inline_text->set_automation_id("CanvasTextInput"));
        inline_text->set_semantic_name("原位文本");
        take(inline_text->set_style({.foreground = colors.text, .background = colors.canvas}));
        inline_status =
            label(inline_popup->body(), "Enter 确认 · Shift+Enter 换行 · Esc 取消", colors.secondary_text, 12);
        take(links.add(inline_popup->closed.connect(
            [this]
            {
                cancel_inline_text();
            })));
        take(links.add(inline_text->input.connect(
            [this](InputEvent &e)
            {
                if (e.kind == InputEvent::Kind::Blur)
                {
                    pending.push_back(
                        [this]
                        {
                            if (!inline_edit || !inline_edit->submitting)
                            {
                                cancel_inline_text();
                            }
                        });
                }
                if (e.kind != InputEvent::Kind::Key || !e.pressed || window.has_text_composition())
                {
                    return;
                }
                if (e.key == Platform::Key::Escape)
                {
                    e.handle();
                    cancel_inline_text();
                }
                else if (e.key == Platform::Key::Enter &&
                         !Platform::has_flag(e.modifiers, Platform::ModifierFlags::Shift))
                {
                    e.handle();
                    pending.push_back(
                        [this]
                        {
                            finish_inline_text();
                        });
                }
            })));
    }

    void Workbench::sync_selection_path()
    {
        if (!selection_path)
        {
            return;
        }
        std::vector<BreadcrumbSegment> path;
        if (current_design() && design_node)
        {
            const auto &file = index.files[*active];
            auto        src  = file.session.document()->snapshot();
            if (src && design_node <= src->nodes.size())
            {
                std::vector<size_t> parents;
                for (auto id = design_node; id; id = src->nodes.at(id - 1).parent)
                {
                    parents.push_back(id);
                }
                std::ranges::reverse(parents);
                const auto key = [this](size_t node)
                {
                    return std::format("{}:{}:{}", *active, design_revision, node);
                };
                path.push_back({key(parents.front()) + ":file", file.name});
                path.push_back({key(parents.front()) + ":component", src->nodes[design_node - 1].component});
                for (auto id : parents)
                {
                    const auto &node    = src->nodes.at(id - 1);
                    auto        caption = node.name.empty() ? node.type : node.name + " · " + node.type;
                    if (!describe_ui_control(TypeDB::instance().snapshot(), node.type))
                    {
                        caption += " [实例]";
                    }
                    path.push_back({key(id), caption});
                }
                // The component entry already targets its root. Keep the actual root key navigable too.
                if (path.size() > 64)
                {
                    path.erase(path.begin() + 2, path.end() - 62);
                }
            }
        }
        take(selection_path->set_path(std::move(path)));
    }

    void Workbench::cancel_inline_text()
    {
        if (inline_edit && inline_edit->request && preview && preview->edit &&
            preview->edit->request == inline_edit->request)
        {
            preview->edit.reset();
            take(properties->set_enabled(true));
            if (current_design() && design_node)
            {
                show_attribute();
            }
        }
        inline_edit.reset();
        if (inline_popup)
        {
            inline_popup->close();
        }
    }

    void Workbench::edit_canvas_text(size_t id, const DiagnosticNode &geometry)
    {
        if (!current_design() || canvas_running())
        {
            return;
        }
        auto       &file = index.files[*active];
        auto       &doc  = *file.session.document();
        auto        src  = doc.snapshot();
        const auto &node = src->nodes.at(id - 1);
        if (node.type != "TextBlock")
        {
            return;
        }
        const auto field = std::ranges::find(node.properties, "Text", &UiSourceProperty::name);
        if (field == node.properties.end() || std::ranges::count(node.properties, "Text", &UiSourceProperty::name) != 1)
        {
            note("文本没有唯一的源码声明，请转到定义");
            return;
        }
        cancel_drag();
        pick_design(id);
        if (!field->literal || node.dynamic || canvas_blocked.contains(id))
        {
            open(*active, field->value, true);
            note("已定位 Text 表达式，运行结果只读");
            return;
        }
        auto literal = doc.read_literal(TypeDB::instance().snapshot(), doc.revision(), id, "Text");
        if (!literal || !file.session.path() ||
            std::ranges::count(hit_nodes, id,
                               [](const auto &pair)
                               {
                                   return pair.second;
                               }) != 1)
        {
            note("文本来源不唯一或不可编辑，请转到源码");
            return;
        }
        auto root = window.inspect({.root = viewport->id()});
        if (!root || root->nodes.empty())
        {
            return;
        }
        const auto view    = root->nodes.front().bounds;
        auto       layout  = inline_anchor->layout();
        layout.margin.left = std::max(0.f, std::max(geometry.bounds.x, geometry.clip.x) - view.x);
        layout.margin.top  = std::max(0.f, std::max(geometry.bounds.y, geometry.clip.y) - view.y);
        take(inline_anchor->set_layout(layout));
        take(inline_text->set_text(literal->value<str>()));
        take(inline_text->set_read_only(false));
        inline_edit = InlineEdit {*active, id, doc.revision(), field->value};
        take(inline_status->set_text("Enter 确认 · Shift+Enter 换行 · Esc 取消"));
        take(inline_popup->open_from(*inline_anchor));
        window.focus(inline_text->id());
        take(inline_text->select({0, inline_text->buffer().text().size()}));
    }

    void Workbench::finish_inline_text()
    {
        if (!inline_edit || inline_edit->submitting || window.has_text_composition())
        {
            return;
        }
        const auto edit = *inline_edit;
        if (!active || *active != edit.file || !current_design())
        {
            cancel_inline_text();
            return;
        }
        auto &doc = *index.files[edit.file].session.document();
        if (doc.revision() != edit.revision)
        {
            cancel_inline_text();
            note("文档已变化，文本修改未提交");
            return;
        }
        const auto  src  = doc.snapshot();
        const auto &node = src->nodes.at(edit.node - 1);
        const auto  at   = std::ranges::find(node.properties, "Text", &UiSourceProperty::name);
        if (at == node.properties.end() || at->value.begin != edit.range.begin || at->value.end != edit.range.end)
        {
            cancel_inline_text();
            note("文本来源已变化");
            return;
        }
        auto candidate = take(projection->candidate(index.files[edit.file]));
        auto result    = candidate->set_literal(TypeDB::instance().snapshot(), candidate->revision(), edit.node, "Text",
                                                nlohmann::json(str(inline_text->buffer().text())).dump());
        if (!result)
        {
            take(inline_status->set_text(result.error().message));
            return;
        }
        if (preview && (!preview->ready || preview->in_flight || preview->stale || preview->edit || !canvas_ready))
        {
            take(inline_status->set_text("请等待画布更新后再确认，文本已保留"));
            return;
        }
        inline_edit->submitting = true;
        commit_design(candidate->text(), edit.node);
        if (doc.revision() != edit.revision || candidate->text() == doc.text())
        {
            cancel_inline_text();
        }
        else if (preview && preview->edit)
        {
            inline_edit->request = preview->edit->request;
            take(inline_text->set_read_only(true));
            take(inline_status->set_text("正在验证文本，草稿已保留"));
        }
        else
        {
            inline_edit->submitting = false;
            take(inline_status->set_text("文本未提交，请重试"));
        }
    }

    void Workbench::show_canvas_context(Point p, bool overlaps, std::optional<DiagnosticSnapshot> sample)
    {
        if (!current_design())
        {
            return;
        }
        if (!sample)
        {
            auto result =
                canvas_sample({.max_nodes = 4096, .max_depth = 128, .max_bytes = 4194304, .root = viewport->id()});
            if (result)
            {
                sample = std::move(*result);
            }
        }
        if (!sample || sample->truncated || sample->nodes.empty())
        {
            log_preview("context_no_sample", {
                                                 {"present", bool(sample)}
            });
            note("画布样本不可用");
            return;
        }
        auto &menu        = overlaps ? overlap_menu : canvas_context;
        auto &connections = overlaps ? overlap_links : canvas_context_links;
        if (!menu)
        {
            menu = add<ContextMenu>(*body, {});
        }
        menu->close();
        connections.disconnect_all();
        connections = ConnectionGroup {};
        menu->body().clear();
        take(menu->set_style({.foreground = colors.text, .background = colors.surface}));
        const auto file      = *active;
        const auto revision  = index.files[file].session.document()->revision();
        const auto stamp     = canvas_stamp();
        const auto session   = preview ? preview->snapshot : std::filesystem::path {};
        const auto selection = selected;
        auto       command   = [&](str caption, std::function<void()> action, bool enabled = true)
        {
            auto item = std::make_unique<MenuItem>();
            take(item->set_text(std::move(caption)));
            take(item->set_enabled(enabled));
            take(item->header().set_style({.foreground = colors.text, .background = colors.surface}));
            take(connections.add(item->clicked.connect(
                [this, file, revision, stamp, session, selection, action = std::move(action)]
                {
                    pending.push_back(
                        [this, file, revision, stamp, session, selection, action]
                        {
                            if (!active || *active != file ||
                                index.files[file].session.document()->revision() != revision || selected != selection ||
                                !preview || preview->snapshot != session ||
                                canvas_stamp().dependencies != stamp.dependencies ||
                                canvas_stamp().revision != stamp.revision || canvas_stamp().frame < stamp.frame ||
                                !current_design())
                            {
                                note("画布已变化，请重新打开菜单");
                                return;
                            }
                            action();
                        });
                })));
            take(menu->append_item(std::move(item)));
        };
        auto src = index.files[file].session.document()->snapshot();
        if (!overlaps)
        {
            for (auto it = sample->nodes.rbegin(); it != sample->nodes.rend(); ++it)
            {
                if (!it->has_layout || !it->clip.contains(p) || !it->bounds.contains(p))
                {
                    continue;
                }
                if (auto target = template_origin(
                        index, it->origin,
                        std::ranges::count_if(sample->nodes,
                                              [&](const auto &other)
                                              {
                                                  return other.origin.source.file == it->origin.source.file &&
                                                         other.origin.source_begin == it->origin.source_begin &&
                                                         other.origin.source_end == it->origin.source_end;
                                              }) > 1))
                {
                    const auto version = index.files[target->file].session.document()->revision();
                    command("编辑重复模板定义",
                            [this, target = *target, version]
                            {
                                if (index.files[target.file].session.document()->revision() != version)
                                {
                                    note("模板源码已变化，请重新定位");
                                    return;
                                }
                                open(target.file, target.range, true);
                                note("已定位共享模板定义；运行值保持只读，修改后所有实例同步预览");
                            });
                    break;
                }
            }
        }
        if (overlaps)
        {
            std::set<size_t> seen;
            for (auto it = sample->nodes.rbegin(); it != sample->nodes.rend() && seen.size() < 128; ++it)
            {
                const auto map = hit_nodes.find(it->id);
                if (map == hit_nodes.end() || !it->has_layout || it->visibility != Visibility::Visible ||
                    !it->bounds.contains(p) || !it->clip.contains(p) || canvas_blocked.contains(map->second) ||
                    !seen.insert(map->second).second)
                {
                    continue;
                }
                const auto &node   = src->nodes.at(map->second - 1);
                const auto  parent = node.parent ? src->nodes[node.parent - 1].type : node.component;
                command(node.type + " " + node.name + " · " + parent,
                        [this, id = node.id]
                        {
                            pick_design(id);
                        });
            }
            if (seen.empty())
            {
                command("没有可定位的重叠控件", [] {}, false);
            }
        }
        else
        {
            const auto &node = src->nodes.at(design_node - 1);
            command(
                "限定视觉检查到当前选区",
                [this]
                {
                    set_visual_region();
                },
                !canvas_running());
            if (visual_region)
            {
                command("清除视觉检查范围",
                        [this]
                        {
                            visual_region.reset();
                            note("已清除视觉检查范围");
                        });
            }
            const bool writable = !canvas_running() && !canvas_blocked.contains(design_node) && !node.dynamic &&
                                  index.files[file].session.path();
            const bool selection_writable =
                writable && std::ranges::all_of(selected,
                                                [&](size_t id)
                                                {
                                                    return !canvas_blocked.contains(id) &&
                                                           !src->nodes.at(id - 1).dynamic &&
                                                           (!canvas_ready || std::ranges::count(hit_nodes, id,
                                                                                                [](const auto &pair)
                                                                                                {
                                                                                                    return pair.second;
                                                                                                }) == 1);
                                                });
            command("选择重叠控件…",
                    [this, p, sample = *sample]
                    {
                        show_canvas_context(p, true, sample);
                    });
            command("定位源码",
                    [this, range = node.declaration]
                    {
                        open(*active, range, true);
                    });
            command(
                "选择父级",
                [this]
                {
                    change_structure(StructureEdit::Parent);
                },
                bool(node.parent));
            command(
                "复制",
                [this]
                {
                    change_structure(StructureEdit::Copy);
                },
                !node.dynamic);
            command(
                writable ? "粘贴到容器" : "粘贴（当前选区只读）",
                [this]
                {
                    change_structure(StructureEdit::Paste);
                },
                writable);
            command(
                "重复",
                [this]
                {
                    change_structure(StructureEdit::Duplicate);
                },
                selection_writable && bool(node.parent));
            command(
                "重命名",
                [this]
                {
                    change_structure(StructureEdit::Rename);
                },
                writable && selected.size() == 1);
            command(
                "删除",
                [this]
                {
                    change_structure(StructureEdit::Remove);
                },
                selection_writable && bool(node.parent));
            command(
                "对齐、分布和选区属性…",
                [this]
                {
                    design_options(Options::Properties);
                },
                selection_writable);
            command(
                "撤销",
                [this]
                {
                    take(tabs.at(*active).editor->undo());
                },
                index.files[file].session.document()->can_undo());
            command("询问 Studio 助手",
                    [this]
                    {
                        ask_assistant();
                    });
        }
        const auto view = sample->nodes.front().bounds;
        take(menu->open_at(*viewport, {p.x - view.x, p.y - view.y}));
        log_preview("context_opened", {
                                          {"open", menu->is_open()},
                                          {"x",    p.x            },
                                          {"y",    p.y            }
        });
    }

    void Workbench::update_drag_scroll(PreviewInput input, bool palette)
    {
        using namespace std::chrono_literals;
        if (!gesture || gesture->pan || gesture->box || gesture->boundary || gesture->handle != PreviewHandle::None)
        {
            return;
        }
        drag_scroll_input   = input;
        drag_scroll_palette = palette;
        if (drag_scroll_timer.valid())
        {
            return;
        }
        drag_scroll_file     = active;
        drag_scroll_revision = index.files[*active].session.document()->revision();
        drag_scroll_timer    = take(app.runtime().scheduler()->schedule_every(
            16ms, PeriodicPolicy::FixedRateSkip, app.runtime().main_executor(),
            [this]
            {
                if (!gesture || !drag_scroll_input || active != drag_scroll_file || !current_design() ||
                    !canvas_ready || index.files[*active].session.document()->revision() != drag_scroll_revision)
                {
                    cancel_drag();
                    return;
                }
                auto sample = window.inspect({.root = viewport->id()});
                if (!sample || sample->truncated || sample->nodes.empty())
                {
                    cancel_drag();
                    return;
                }
                const auto &node      = sample->nodes.front();
                auto        placement = window.inspect({.root = native_canvas->id()});
                if (!node.has_layout || !placement || placement->nodes.empty() || !placement->nodes.front().has_layout)
                {
                    return;
                }
                if (drag_scroll_replay)
                {
                    auto e             = *drag_scroll_input;
                    drag_scroll_replay = false;
                    if (e.stamp.dependencies != canvas_stamp().dependencies)
                    {
                        cancel_drag();
                        return;
                    }
                    e.stamp = canvas_stamp();
                    pointer(e, drag_scroll_palette);
                    return;
                }
                const auto p = drag_scroll_input->event.position;
                if (!node.bounds.contains(p) || !node.clip.contains(p))
                {
                    return;
                }
                const auto edge = [](float p, float low, float high)
                {
                    return p < low + 24    ? -std::clamp((low + 24 - p) / 3, 0.f, 8.f)
                           : p > high - 24 ? std::clamp((p - high + 24) / 3, 0.f, 8.f)
                                           : 0.f;
                };
                const Point delta {edge(p.x, node.bounds.x, node.bounds.x + node.bounds.width),
                                   edge(p.y, node.bounds.y, node.bounds.y + node.bounds.height)};
                if (delta == Point {})
                {
                    return;
                }
                if (drag_scroll_input->stamp.dependencies != canvas_stamp().dependencies)
                {
                    cancel_drag();
                    note("画布已更新，拖动已取消");
                    return;
                }
                const auto scroll = viewport->scroll();
                take(viewport->change_view({scroll.x + delta.x, scroll.y + delta.y}, viewport->zoom()));
                drag_scroll_input->event.kind = InputEvent::Kind::Move;
                drag_scroll_replay            = true;
            }));
    }
} // namespace StudioProject
