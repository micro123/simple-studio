#include "workbench.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/native_gui/menu.hpp>
#include "toolbox.hpp"
#include <libsimple/native_gui/preview_settings.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace StudioProject
{
    using namespace StudioUi;

    class CanvasNavigation final: public Control
    {
    public:
        CanvasNavigation()
        {
            set_focusable(true);
        }

        bool on_event(const InputEvent &) override
        {
            return true;
        }

        std::optional<Platform::CursorKind> on_pointer_cursor(Point) const override
        {
            return Platform::CursorKind::Grab;
        }
    };

    void Workbench::set_canvas_navigation(bool enabled)
    {
        canvas_pan.reset();
        cancel_drag();
        space_pan              = false;
        canvas_navigation_mode = enabled;
        take(canvas_navigation->set_visibility(enabled ? Visibility::Visible : Visibility::Collapsed));
        take(canvas_mode->set_selected_key(enabled ? "移动缩放" : "交互"));
        take(design_status->set_text(enabled ? "移动缩放 · 左键拖动 · 滚轮缩放" : "交互 · 中键或空格加左键平移"));
        report = true;
    }

    bool Workbench::navigate_canvas(InputEvent &event)
    {
        using K = InputEvent::Kind;
        if (event.kind == K::Blur || event.kind == K::Cancel)
        {
            canvas_pan.reset();
            space_pan = false;
            return false;
        }
        if (event.kind == K::Key && event.key == Platform::Key::Space)
        {
            space_pan = event.pressed;
            event.handle();
            return true;
        }
        const auto position = event.root_position;
        if ((event.kind == K::Down || event.kind == K::DoubleClick) &&
            (event.button == 2 || (!event.button && (canvas_navigation_mode || space_pan))))
        {
            canvas_pan = std::pair {position, viewport->scroll()};
            event.handle();
            return true;
        }
        if (canvas_pan && (event.kind == K::Move || event.kind == K::Up))
        {
            if (event.kind == K::Move)
            {
                auto [start, scroll] = *canvas_pan;
                take(viewport->change_view({scroll.x + start.x - position.x, scroll.y + start.y - position.y},
                                           viewport->zoom()));
                metrics_pending = report = true;
            }
            else
            {
                canvas_pan.reset();
            }
            event.handle();
            return true;
        }
        if (canvas_navigation_mode && event.kind == K::Wheel)
        {
            const auto before = viewport->zoom();
            const auto after  = std::clamp(before * (event.wheel.y > 0 ? .8f : 1.25f), .25f, 8.f);
            const auto anchor = event.position;
            const auto scroll = viewport->scroll();
            take(viewport->change_view(
                {(scroll.x + anchor.x) * after / before - anchor.x, (scroll.y + anchor.y) * after / before - anchor.y},
                after));
            take(zoom_label->set_text(std::format("{:.0f}%", after * 100)));
            metrics_pending = report = true;
            event.handle();
            return true;
        }
        return false;
    }

    class Guides final: public Control
    {
    public:
        Rect              parent {}, clip {}, outline {};
        Point             origin {};
        std::vector<Rect> siblings;
        bool              active {};

        void on_draw(DrawContext &context) override
        {
            if (!active)
            {
                return;
            }
            auto size   = arranged_size();
            auto draw   = context.clipped({0, 0, size.x, size.y});
            auto stroke = [&](Rect r, Color ink)
            {
                float x = r.x - origin.x, y = r.y - origin.y;
                Point line[] = {
                    {x,           y           },
                    {x + r.width, y           },
                    {x + r.width, y + r.height},
                    {x,           y + r.height},
                    {x,           y           }
                };
                draw.polyline(line, ink, 1);
            };
            auto ink = draw.style().accent;
            stroke(outline, ink);
            stroke(parent, ink);
            stroke(clip, draw.style().border);
            auto edge = [&](Point a, Point b)
            {
                Point line[] = {
                    {a.x - origin.x, a.y - origin.y},
                    {b.x - origin.x, b.y - origin.y}
                };
                draw.polyline(line, ink, 1);
            };
            for (auto r : siblings)
            {
                for (float f : {0.f, .5f, 1.f})
                {
                    auto x = r.x + r.width * f, y = r.y + r.height * f;
                    if (std::abs(x - (outline.x + outline.width * f)) < 1)
                    {
                        edge({x, parent.y}, {x, parent.y + parent.height});
                    }
                    if (std::abs(y - (outline.y + outline.height * f)) < 1)
                    {
                        edge({parent.x, y}, {parent.x + parent.width, y});
                    }
                }
                if (r.y + r.height < outline.y && r.x < outline.x + outline.width && outline.x < r.x + r.width)
                {
                    edge({outline.x + 5, r.y + r.height}, {outline.x + 5, outline.y});
                }
                if (r.x + r.width < outline.x && r.y < outline.y + outline.height && outline.y < r.y + r.height)
                {
                    edge({r.x + r.width, outline.y + 5}, {outline.x, outline.y + 5});
                }
            }
        }
    };

    void Workbench::setup_design(Container &grid, Button &drag, UiComponent *shell, Container &tree_host)
    {
        take(NativeDesigner::register_preview_models());
        canvas        = add<UiHost>(*viewport, {.width = 640, .height = 360}, window);
        native_canvas = add<ExternalView>(*canvas, {.width = 640, .height = 360});
        take(native_canvas->set_automation_id("ProjectCanvas"));
        take(links.add(native_canvas->input.connect(
            [this](InputEvent &event)
            {
                if (gesture && !canvas_running())
                {
                    if (event.kind == InputEvent::Kind::Cancel || event.kind == InputEvent::Kind::Blur ||
                        (event.kind == InputEvent::Kind::Key && event.pressed && event.key == Platform::Key::Escape))
                    {
                        log_preview("drag_local_cancel", {
                                                             {"kind", int(event.kind)}
                        });
                        cancel_drag();
                    }
                    else if (event.kind == InputEvent::Kind::Up && event.button == 0)
                    {
                        auto release = event;
                        log_preview("drag_local_up", {
                                                         {"x", event.root_position.x},
                                                         {"y", event.root_position.y}
                        });
                        release.position = event.root_position;
                        if (drag_scroll_timer.valid())
                        {
                            drag_scroll_input  = PreviewInput {release, 0, canvas_stamp()};
                            drag_scroll_replay = true;
                        }
                        pending.push_back(
                            [this, release]
                            {
                                if (gesture && !drag_scroll_replay)
                                {
                                    pointer({release, canvas_hit(release.position), canvas_stamp()});
                                }
                            });
                    }
                }
                navigate_canvas(event);
            })));
        take(links.add(viewport->input.connect(
            [this](InputEvent &event)
            {
                if (!event.handled)
                {
                    navigate_canvas(event);
                }
            })));
        take(links.add(native_canvas->forwarded.connect(
            [this](const InputEvent &event)
            {
                const bool paste = event.kind == InputEvent::Kind::Key && event.pressed &&
                                   ((event.key == Platform::Key::V &&
                                     Platform::has_flag(event.modifiers, Platform::ModifierFlags::Control)) ||
                                    (event.key == Platform::Key::Insert &&
                                     Platform::has_flag(event.modifiers, Platform::ModifierFlags::Shift)));
                if (paste || event.kind == InputEvent::Kind::Focus || event.kind == InputEvent::Kind::Context)
                {
                    if (auto clipboard = app.read_clipboard())
                    {
                        canvas_command({
                            {"op",   "clipboard"    },
                            {"text", clipboard->text}
                        });
                    }
                }
                canvas_command({
                    {"op",    "input"},
                    {"event", event  }
                });
            })));
        take(links.add(native_canvas->semantic_requested.connect(
            [this](u64 node, ExternalSemanticAction action)
            {
                canvas_command({
                    {"op",    "semantic"                             },
                    {"node",  node                                   },
                    {"focus", action == ExternalSemanticAction::Focus}
                });
            })));

        canvas_navigation = add<CanvasNavigation>(grid, {.row = 2, .column = 0});
        take(canvas_navigation->set_automation_id("CanvasNavigation"));
        take(links.add(canvas_navigation->input.connect(
            [this](InputEvent &event)
            {
                navigate_canvas(event);
            })));
        canvas_mode = dynamic_cast<SegmentedButton *>(shell->named("CanvasMode"));
        IconSource interact, navigate;
        interact.path.strokes = {
            {{.2f, .12f},
             {.2f, .84f},
             {.4f, .64f},
             {.58f, .94f},
             {.73f, .86f},
             {.55f, .57f},
             {.84f, .57f},
             {.2f, .12f}}
        };
        navigate.path.strokes = {
            {{.5f, .08f}, {.5f, .92f}},
            {{.08f, .5f}, {.92f, .5f}},
            {{.32f, .25f}, {.5f, .08f}, {.68f, .25f}},
            {{.32f, .75f}, {.5f, .92f}, {.68f, .75f}},
            {{.25f, .32f}, {.08f, .5f}, {.25f, .68f}},
            {{.75f, .32f}, {.92f, .5f}, {.75f, .68f}}
        };
        take(canvas_mode->set_items({
            {.key                 = "交互",
             .icon                = interact,
             .selected_background = colors.info_surface,
             .selected_foreground = colors.info_text},
            {.key                 = "移动缩放",
             .icon                = navigate,
             .selected_background = colors.info_surface,
             .selected_foreground = colors.info_text}
        }));
        take(links.add(canvas_mode->selection_changed.connect(
            [this](const auto &keys)
            {
                set_canvas_navigation(keys.front() == "移动缩放");
            })));
        guides = add<Guides>(grid, {.row = 2, .column = 0});
        take(guides->set_hit_test_visible(false));
        set_canvas_navigation(false);
        setup_design_experience(grid);
        take(guides->set_style({.border = colors.secondary_text, .accent = colors.focus}));

        // Keep ListBox virtualization, selection, keyboard and accessibility semantics.
        struct StructureList final: ListBox
        {
            using ListBox::make_list_row;
            using ListBox::arranged_size;
        };

        auto *tree = add<StructureList>(tree_host, {.flex = 1});
        structure  = tree;
        tree->set_semantics("控件树", Role::List);
        constexpr float row_height = 27;
        take(tree->set_row_height(row_height));
        take(tree->set_multiple_selection(true));
        take(tree->set_selection_border_visible(false));
        take(tree->set_row_colors({.hover = colors.hover, .selection = colors.info_surface}));
        auto *tip    = dynamic_cast<ToolTip *>(shell->named("StructureTip"));
        auto *hint   = dynamic_cast<TextBlock *>(shell->named("StructureHint"));
        auto *menu   = dynamic_cast<ContextMenu *>(shell->named("StructureMenu"));
        rename_box   = dynamic_cast<Popup *>(shell->named("RenameBox"));
        name_error   = dynamic_cast<TextBlock *>(shell->named("NameError"));
        name_title   = dynamic_cast<TextBlock *>(shell->named("NameTitle"));
        control_name = dynamic_cast<TextBox *>(shell->named("ControlName"));
        using E      = StructureEdit;
        auto entry   = [&](const char *title, E action, const char *shortcut = nullptr)
        {
            auto item = std::make_unique<MenuItem>();
            take(item->set_text(title));
            if (shortcut)
            {
                take(item->set_shortcut_hint(shortcut));
            }
            take(item->header().set_style({.foreground = colors.text, .background = colors.surface}));
            take(links.add(item->clicked.connect(
                [this, action]
                {
                    pending.push_back(
                        [this, action]
                        {
                            change_structure(action);
                        });
                })));
            take(menu->append_item(std::move(item)));
        };
        entry("重命名", E::Rename, "F2");
        entry("剪切", E::Cut, "Ctrl+X");
        entry("复制", E::Copy, "Ctrl+C");
        entry("粘贴到容器", E::Paste, "Ctrl+V");
        entry("插入工具箱选项", E::Insert);
        entry("用面板包裹", E::Wrap);
        entry("解包容器", E::Unwrap);
        entry("上移", E::Up);
        entry("下移", E::Down);
        entry("转到定义", E::Definition);
        entry("删除", E::Remove, "Delete");
        entry("查看组件实例", E::Instances);
#ifdef STUDIO_PROJECT_TOOL
        entry("询问 Studio 助手", E::Ask);
#endif
        take(links.add(control_name->input.connect(
            [this](InputEvent &e)
            {
                if (e.kind == InputEvent::Kind::Key && e.pressed && e.key == Platform::Key::Enter &&
                    !window.has_text_composition())
                {
                    e.handle();
                    pending.push_back(
                        [this]
                        {
                            change_structure(StructureEdit::ApplyName);
                        });
                }
            })));
        take(tree->set_factory(
            [this, tree, tip, hint](const SequenceRow           &source,
                                    Ref<const ISequenceSnapshot> snapshot) -> Result<RepeaterItem>
            {
                const auto &item = tree_rows.at(source.source_row);
                auto        row  = take(tree->make_list_row(source, snapshot->info(), item.caption,
                                                            structure_item(item, colors), 2048 + item.caption.size()));
                struct Owner
                {
                    std::shared_ptr<void> original;
                    Connection            input;
                };
                auto owner      = std::make_shared<Owner>();
                owner->original = std::move(row.owner);
                owner->input    = take(row.control->input.connect(
                    [this, tree, tip, hint, button = row.control.get(), row_index = source.source_row,
                     start = std::optional<Point> {}](InputEvent &e) mutable
                    {
                        if (e.kind == InputEvent::Kind::PointerLeave || e.kind == InputEvent::Kind::Down)
                        {
                            tip->close();
                        }
                        using K = InputEvent::Kind;
                        if (e.kind == K::Cancel)
                        {
                            start.reset();
                        }
                        if (e.kind == K::Click && !Platform::has_flag(e.modifiers, Platform::ModifierFlags::Control) &&
                            !Platform::has_flag(e.modifiers, Platform::ModifierFlags::Shift))
                        {
                            e.handle();
                            window.focus(structure->id());
                            take(structure->choose(row_index));
                        }
                        if (start && (e.kind == K::Move || e.kind == K::Up))
                        {
                            const auto point = *start;
                            if (e.kind == K::Up)
                            {
                                start.reset();
                            }
                            if (std::abs(point.y - e.position.y) + std::abs(point.x - e.position.x) >= 5)
                            {
                                e.handle();
                                constexpr float height = row_height;
                                const float     top    = (float(row_index) - float(structure->first_row())) * height -
                                                         structure->scroll_inset();
                                auto            bounds = tree->arranged_size();
                                auto            delta  = std::floor(e.position.y / height);
                                auto            row    = static_cast<int>(row_index) + int(delta);
                                if (e.position.x < 0 || e.position.x >= bounds.x || top + e.position.y < 0 ||
                                    top + e.position.y >= bounds.y || row < 0 || size_t(row) >= tree_rows.size())
                                {
                                    note("请放到可见的控件树行");
                                    return;
                                }
                                auto  offset = e.position.y - delta * height;
                                auto  edge   = offset < 7    ? TreeDrop::Before
                                               : offset > 20 ? TreeDrop::After
                                                             : TreeDrop::Inside;
                                auto &target = tree_rows[row];
                                if (e.kind == K::Move)
                                {
                                    note(str(edge == TreeDrop::Before  ? "移到前面    "
                                             : edge == TreeDrop::After ? "移到后面    "
                                                                       : "移入容器    ") +
                                         target.caption);
                                    return;
                                }
                                pending.push_back(
                                    [this, id = tree_rows.at(row_index).node, dest = target.node, edge]
                                    {
                                        if (!current_design() || !index.files[*active].session.path())
                                        {
                                            return;
                                        }
                                        auto doc   = take(projection->candidate(index.files[*active]));
                                        auto ids   = std::ranges::find(selected, id) == selected.end()
                                                         ? std::vector<size_t> {id}
                                                         : selected;
                                        auto moved = move_tree_nodes(*doc, doc->revision(), std::move(ids), dest, edge);
                                        if (!moved)
                                        {
                                            note(moved.error().message);
                                            return;
                                        }
                                        commit_design(doc->text(), moved->front());
                                        if (edited)
                                        {
                                            keep_selection = std::move(*moved);
                                            note("已移动控件");
                                        }
                                    });
                                return;
                            }
                        }
                        if (e.kind == InputEvent::Kind::Context)
                        {
                            tip->close();
                            const auto id = tree_rows.at(row_index).node;
                            pending.push_back(
                                [this, id]
                                {
                                    if (id != design_node)
                                    {
                                        pick_design(id, false, std::ranges::find(selected, id) != selected.end());
                                    }
                                });
                        }
                        if (e.kind == InputEvent::Kind::PointerEnter)
                        {
                            auto &entry = tree_rows.at(row_index);
                            if (entry.caption.size() + entry.depth * 2 > 18 || entry.name.size() > 11 ||
                                entry.instance || entry.dynamic || entry.read_only || entry.locked || entry.masked)
                            {
                                take(hint->set_text(entry.caption));
                                take(tip->show_at(*button, {20, row_height}));
                            }
                        }
                        if (e.kind == InputEvent::Kind::Down && !e.button)
                        {
                            auto &entry = tree_rows.at(row_index);
                            auto  left  = std::min<size_t>(entry.depth, 8) * 12;
                            if (entry.branch && e.position.x >= left && e.position.x < left + 17)
                            {
                                e.handle();
                                pending.push_back(
                                    [this, id = entry.node, fold = !entry.folded]
                                    {
                                        fold_structure(id, fold);
                                    });
                            }
                            else
                            {
                                start = e.position;
                            }
                        }
                    }));
                row.owner       = std::move(owner);
                return row;
            }));
        take(toolbox->set_editable(true));
        take(toolbox->set_item_height(toolbox_row_height));
        for (auto *combo : {toolbox, component_field, edit_scope, category})
        {
            take(combo->set_item_factory(
                [this, combo](const LookupEntry &entry) -> Result<std::unique_ptr<Control>>
                {
                    if (combo == toolbox)
                    {
                        return toolbox_item(entry.stable_key, colors.info_text);
                    }
                    auto label = std::make_unique<TextBlock>();
                    take(label->set_text(entry.fallback_label));
                    take(label->set_layout({.vertical_alignment = Alignment::Center}));
                    label->set_wrap(false);
                    label->set_scroll_on_overflow(true);
                    take(label->set_hit_test_visible(false));
                    take(label->set_style({.font_size = 13}));
                    return label;
                }));
        }
        take(changes->set_read_only(true));
        take(extract_name->set_text("NewPart"));
        take(edit_scope->set_options({
            .entries = {{"instance", str("instance"), "当前实例"}, {"default", str("default"), "共享默认"}}
        }));
        take(edit_scope->set_selection({
            {"instance", str("instance")}
        }));
        favorites = settings.favorites;
        catalog();
        take(links.add(toolbox->selection_changed.connect(
            [this](const auto &)
            {
                pending.push_back(
                    [this]
                    {
                        if (current_design() && design_node)
                        {
                            catalog();
                            decorate();
                        }
                    });
            })));
        for (auto *combo : {component_field, edit_scope})
        {
            take(links.add(combo->selection_changed.connect(
                [this](const auto &)
                {
                    pending.push_back(
                        [this]
                        {
                            if (current_design() && design_node)
                            {
                                component_info(false);
                            }
                        });
                })));
        }
        take(links.add(window.design_input.connect(
            [this](const PreviewInput &event)
            {
                pending.push_back(
                    [this, event]
                    {
                        pointer(event);
                    });
            })));
        take(links.add(drag.input.connect(
            [this](const InputEvent &event)
            {
                auto e     = event;
                e.position = e.root_position;
                pending.push_back(
                    [this, e]
                    {
                        pointer({e, canvas_hit(e.position), canvas_stamp()}, true);
                    });
            })));
        auto design_shortcut = [this](InputEvent &event)
        {
            if (event.kind == InputEvent::Kind::Blur)
            {
                space_pan = false;
            }
            if (event.kind == InputEvent::Kind::Key && event.key == Platform::Key::Space)
            {
                space_pan     = event.pressed;
                event.handled = true;
            }
            if (event.kind == InputEvent::Kind::Key && event.pressed &&
                (event.key == Platform::Key::Left || event.key == Platform::Key::Right))
            {
                event.handle();
                pending.push_back(
                    [this, fold = event.key == Platform::Key::Left]
                    {
                        fold_structure(design_node, fold);
                    });
            }
            if (event.kind == InputEvent::Kind::Key && event.pressed &&
                !Platform::has_flag(event.modifiers, Platform::ModifierFlags::Shift) &&
                !Platform::has_flag(event.modifiers, Platform::ModifierFlags::Control) &&
                (event.key == Platform::Key::Down || event.key == Platform::Key::Up))
            {
                if (auto current = structure->selected_index())
                {
                    event.handle();
                    if (event.key == Platform::Key::Down && *current + 1 < tree_rows.size())
                    {
                        take(structure->choose(*current + 1));
                    }
                    if (event.key == Platform::Key::Up && *current)
                    {
                        take(structure->choose(*current - 1));
                    }
                }
            }
            if (event.kind == InputEvent::Kind::Key && event.pressed && !event.handled)
            {
                pending.push_back(
                    [this, event]
                    {
                        design_key(event);
                    });
            }
        };
        take(links.add(structure->input.connect(design_shortcut)));
        take(links.add(viewport->input.connect(design_shortcut)));
        take(links.add(viewport->input.connect(
            [this](InputEvent &event)
            {
                if (event.kind == InputEvent::Kind::Context && event.source == InputSource::Keyboard)
                {
                    event.handle();
                    pending.push_back(
                        [this, event]
                        {
                            pointer({event, 0, canvas_stamp()});
                        });
                }
            })));
    }

    void Workbench::zoom(float factor)
    {
        cancel_drag();
        if (!factor)
        {
            auto tree = canvas_sample({.root = viewport->id()});
            if (!tree || tree->nodes.empty())
            {
                return;
            }
            auto  r = tree->nodes.front().bounds;
            Point size {r.width, r.height};
            factor = std::min((size.x - 12) / canvas->layout().width.value_or(640),
                              (size.y - 12) / canvas->layout().height.value_or(360));
            take(viewport->change_view({}, std::clamp(factor, .25f, 8.f)));
        }
        else if (factor == 1.f)
        {
            take(viewport->change_view({}, 1.f));
        }
        else
        {
            take(viewport->set_zoom(std::clamp(factor, .25f, 8.f)));
        }
        take(zoom_label->set_text(std::format("{:.0f}%", viewport->zoom() * 100)));
        metrics_pending = report = true;
    }

    void Workbench::design_key(const InputEvent &event)
    {
        using K = Platform::Key;
        using E = StructureEdit;
        if (event.key == K::Space)
        {
            space_pan = event.pressed;
            return;
        }
        if (!current_design() || !event.pressed)
        {
            return;
        }
        bool ctrl = Platform::has_flag(event.modifiers, Platform::ModifierFlags::Control);
        if (event.key == K::Escape)
        {
            cancel_drag();
            cancel_extract();
        }
        else if (event.key == K::F2)
        {
            change_structure(E::Rename);
        }
        else if (ctrl && event.key == K::X)
        {
            change_structure(E::Cut);
        }
        else if (ctrl && event.key == K::C)
        {
            change_structure(E::Copy);
        }
        else if (ctrl && event.key == K::V)
        {
            change_structure(E::Paste);
        }
        else if (ctrl && event.key == K::D)
        {
            change_structure(E::Duplicate);
        }
        else if (ctrl && (event.key == K::Z || event.key == K::Y))
        {
            auto *editor = tabs.at(*active).editor;
            if (event.key == K::Z && index.files[*active].session.document()->can_undo())
            {
                take(editor->undo());
            }
            if (event.key == K::Y && index.files[*active].session.document()->can_redo())
            {
                take(editor->redo());
            }
        }
        else if (event.key == K::Delete)
        {
            change_structure(E::Remove);
        }
        else if (event.key == K::Equal)
        {
            zoom(viewport->zoom() * 1.25f);
        }
        else if (event.key == K::Minus)
        {
            zoom(viewport->zoom() * .8f);
        }
        else if (event.key == K::Digit0)
        {
            zoom(1);
        }
        else if (event.key == K::Digit1)
        {
            zoom(0);
        }
        else if (event.key == K::Digit2 && mounted.contains(design_node))
        {
            auto tree =
                canvas_sample({.max_nodes = 4096, .max_depth = 128, .max_bytes = 4194304, .root = viewport->id()});
            if (!tree || tree->truncated || tree->nodes.empty())
            {
                return;
            }
            auto view = tree->nodes.front().bounds;
            Rect box {};
            for (const auto &item : tree->nodes)
            {
                auto found = hit_nodes.find(item.id);
                if (found == hit_nodes.end() || !item.has_layout ||
                    std::ranges::find(selected, found->second) == selected.end())
                {
                    continue;
                }
                const auto r = item.bounds;
                if (r.width <= 0 || r.height <= 0)
                {
                    continue;
                }
                if (!box.width)
                {
                    box = r;
                    continue;
                }
                const auto x = std::min(box.x, r.x), y = std::min(box.y, r.y);
                box = {x, y, std::max(box.x + box.width, r.x + r.width) - x,
                       std::max(box.y + box.height, r.y + r.height) - y};
            }
            if (!box.width)
            {
                return;
            }
            auto old    = viewport->zoom();
            auto offset = viewport->scroll();
            auto factor =
                std::clamp(old * std::min((view.width - 32) / box.width, (view.height - 32) / box.height), .25f, 8.f);
            auto ratio = factor / old;
            take(viewport->change_view(
                {std::max(0.f, (offset.x + box.x - view.x + box.width / 2) * ratio - view.width / 2),
                 std::max(0.f, (offset.y + box.y - view.y + box.height / 2) * ratio - view.height / 2)},
                factor));
            take(zoom_label->set_text(std::format("{:.0f}%", factor * 100)));
            metrics_pending = report = true;
        }
        else if (event.key == K::Backspace)
        {
            change_structure(E::Parent);
        }
    }

    void Workbench::cancel_drag()
    {
        if (gesture && gesture->moved)
        {
            metrics_pending = true;
        }
        drag_scroll_timer.cancel();
        drag_scroll_timer = {};
        drag_scroll_input.reset();
        drag_scroll_replay = false;
        gesture.reset();
        guides->active = false;
        guides->request_redraw();
        (void)canvas_outline({}, {});
    }

    void Workbench::measure_selection()
    {
        if (!mounted.contains(design_node) || canvas_blocked.contains(design_node) || proposed || definition)
        {
            metrics_pending = false;
            return;
        }
        auto tree = canvas_sample({.root = canvas->id()});
        if (!tree || tree->truncated)
        {
            metrics_pending = false;
            return;
        }
        auto item = std::ranges::find(tree->nodes, mounted.at(design_node), &DiagnosticNode::id);
        if (item == tree->nodes.end() || !item->has_layout)
        {
            return;
        }
        metrics_pending = false;
        auto &layout    = item->layout;
        auto &node      = index.files[*active].session.document()->snapshot()->nodes.at(design_node - 1);
        auto  limit     = [](std::optional<float> v)
        {
            return v ? std::format("{:.0f}", *v) : str("∞");
        };
        auto label =
            str(canvas_running() ? "运行 · 属性    " : "编辑    ") +
            std::format("{}  {}    ·    {:.0f} × {:.0f} dp    宽 {:.0f}–{}    高 {:.0f}–{}", node.type, node.name,
                        item->bounds.width / viewport->zoom(), item->bounds.height / viewport->zoom(), layout.min_width,
                        limit(layout.max_width), layout.min_height, limit(layout.max_height));
        if (node.type == "Grid")
        {
            label += "    拖动行列边界调整尺寸";
        }
        if (selected.size() > 1)
        {
            label = std::format("已选 {} 项    ", selected.size()) + label;
        }
        take(design_status->set_text(label));
        report = true;
    }

    static std::optional<unsigned> track(const std::vector<Rect> &tracks, Point p)
    {
        for (unsigned i = 0; i < tracks.size(); ++i)
        {
            if (tracks[i].contains(p))
            {
                return i;
            }
        }
        return {};
    }

    void Workbench::pointer(PreviewInput input, bool palette)
    {
        using K = InputEvent::Kind;
        auto &e = input.event;
        if (!designing || canvas_running())
        {
            return;
        }
        if (e.kind == K::Key)
        {
            design_key(e);
            return;
        }
        if (e.kind == K::Cancel || e.kind == K::Blur)
        {
            cancel_drag();
            return;
        }
        if (drag_scroll_replay && drag_scroll_input && drag_scroll_input->event.kind == K::Up)
        {
            return;
        }
        if (!current_design() || !canvas_ready || proposed)
        {
            return;
        }
        auto       p    = e.position;
        const bool ctrl = Platform::has_flag(e.modifiers, Platform::ModifierFlags::Control);
        if (e.kind == K::Wheel)
        {
            if (ctrl)
            {
                zoom(viewport->zoom() * (e.wheel.y > 0 ? .8f : 1.25f));
            }
            else
            {
                auto offset = viewport->scroll();
                take(viewport->change_view({offset.x + e.wheel.x, offset.y + e.wheel.y}, viewport->zoom()));
            }
            return;
        }
        if (e.kind != K::Down && e.kind != K::Up && e.kind != K::Move && e.kind != K::Context &&
            e.kind != K::DoubleClick)
        {
            return;
        }
        if (e.kind == K::Move && !gesture)
        {
            return;
        }
        if (e.button == 1)
        {
            log_preview("context_input", {
                                             {"kind",    int(e.kind)     },
                                             {"current", current_design()}
            });
        }
        if (gesture && gesture->pan)
        {
            auto &g = *gesture;
            if (e.kind == K::Move)
            {
                take(viewport->change_view({g.scroll.x + g.start.x - p.x, g.scroll.y + g.start.y - p.y},
                                           viewport->zoom()));
            }
            if (e.kind == K::Up)
            {
                cancel_drag();
                report = true;
            }
            return;
        }
        if (input.stamp != canvas_stamp() || input.stamp.dependencies != design_generation || !input.stamp.frame)
        {
            cancel_drag();
            note("画布已更新，拖动已取消");
            return;
        }
        auto scene = canvas_sample({.max_nodes = 4096, .max_depth = 128, .max_bytes = 4194304, .root = viewport->id()});
        if (!scene || scene->truncated)
        {
            if (!scene && scene.error().kind == ErrorKind::Stale && gesture && drag_scroll_timer.valid())
            {
                drag_scroll_input  = input;
                drag_scroll_replay = true;
                return;
            }
            if (e.button == 1)
            {
                log_preview("context_sample_failed", {
                                                         {"message", scene ? "truncated" : scene.error().message}
                });
            }
            cancel_drag();
            return;
        }
        auto find = [&](NodeId id) -> const DiagnosticNode *
        {
            auto it = std::ranges::find(scene->nodes, id, &DiagnosticNode::id);
            return it == scene->nodes.end() ? nullptr : &*it;
        };
        auto src    = index.files[*active].session.document()->snapshot();
        auto locate = [&](NodeId id) -> size_t
        {
            for (auto *view = find(id); view; view = find(view->parent))
            {
                if (hit_nodes.contains(view->id))
                {
                    const auto node = hit_nodes.at(view->id);
                    return canvas_blocked.contains(node) ? 0 : node;
                }
            }
            return 0;
        };
        if (e.kind == K::Context || (e.kind == K::Up && e.button == 1))
        {
            if (e.source == InputSource::Keyboard && mounted.contains(design_node))
            {
                if (auto selected_node = find(mounted.at(design_node)))
                {
                    p = {selected_node->bounds.x + selected_node->bounds.width / 2,
                         selected_node->bounds.y + selected_node->bounds.height / 2};
                }
            }
            if (e.source != InputSource::Keyboard)
            {
                if (auto id = locate(input.hit); id && std::ranges::find(selected, id) == selected.end())
                {
                    pick_design(id, false);
                }
            }
            show_canvas_context(p, false, std::move(*scene));
            return;
        }
        // PreviewInput preserves the native click count on Down; regular controls
        // receive DoubleClick after Scene routing. Both use the native count.
        if (e.kind == K::DoubleClick || (e.kind == K::Down && e.clicks == 2 && e.button == 0))
        {
            const auto  id       = locate(input.hit);
            const auto *geometry = find(input.hit);
            const auto *remote   = canvas_node(input.hit);
            if (remote)
            {
                if (auto target = template_origin(
                        index, remote->view.origin,
                        std::ranges::count_if(scene->nodes,
                                              [&](const auto &other)
                                              {
                                                  return other.origin.source.file == remote->view.origin.source.file &&
                                                         other.origin.source_begin ==
                                                             remote->view.origin.source_begin &&
                                                         other.origin.source_end == remote->view.origin.source_end;
                                              }) > 1))
                {
                    pending.push_back(
                        [this, target = *target, revision = index.files[target->file].session.document()->revision()]
                        {
                            if (index.files[target.file].session.document()->revision() != revision)
                            {
                                note("模板源码已变化，请重新定位");
                                return;
                            }
                            open(target.file, target.range, true);
                            note("已定位重复模板定义；编辑源码后所有实例同步预览，运行值保持只读");
                        });
                    return;
                }
            }
            if (geometry && remote && remote->view.origin.type == "TextBlock")
            {
                const auto &origin      = remote->view.origin;
                auto        source_file = std::ranges::find(index.files, origin.source.file, &File::name);
                if (source_file != index.files.end())
                {
                    auto source = source_file->session.document()->snapshot();
                    if (source && source->digest == origin.source_digest)
                    {
                        auto declaration = std::ranges::find_if(source->nodes,
                                                                [&](const auto &n)
                                                                {
                                                                    return n.declaration.begin == origin.source_begin &&
                                                                           n.declaration.end == origin.source_end;
                                                                });
                        if (declaration != source->nodes.end())
                        {
                            if (std::ranges::count(declaration->properties, "Text", &UiSourceProperty::name) > 1)
                            {
                                note("存在多个 Text 声明，请在源码中确认");
                                return;
                            }
                            auto text = std::ranges::find(declaration->properties, "Text", &UiSourceProperty::name);
                            if (text != declaration->properties.end() &&
                                (source_file->name != index.files[*active].name || declaration->dynamic ||
                                 !text->literal))
                            {
                                open(size_t(source_file - index.files.begin()), text->value, true);
                                note("已定位 Text 声明，运行结果只读");
                                return;
                            }
                        }
                    }
                }
            }
            if (id && geometry)
            {
                edit_canvas_text(id, *geometry);
            }
            return;
        }
        if (e.kind == K::Down)
        {
            // Keep shortcuts outside the preview, with the canvas as the context target.
            // Native child retains capture and keyboard focus until its input sequence completes.
            auto id = palette ? 0 : locate(input.hit);
            if (!palette && e.button == 1 && id)
            {
                // Preview input and the viewport bounds are both in client dp.
                // Only the content inside the viewport is zoomed and scrolled.
                return;
            }
            bool       box  = !palette && Platform::has_flag(e.modifiers, Platform::ModifierFlags::Alt);
            const bool pan  = e.button == 2 || (!palette && space_pan);
            const bool copy = ctrl && !palette && !pan && !box && id && input.handle == PreviewHandle::None;
            if (!palette && !box && !pan && !ctrl && !e.button && selected.size() == 1 &&
                !canvas_blocked.contains(design_node) && mounted.contains(design_node) &&
                src->nodes[design_node - 1].type == "Grid")
            {
                auto grid = canvas_layout(mounted.at(design_node));
                if (grid && grid->flow == Flow::Grid && grid->clip.contains(p) && grid->content.contains(p))
                {
                    for (bool columns : {true, false})
                    {
                        auto &tracks = columns ? grid->columns : grid->rows;
                        for (size_t i = 1; i < tracks.size(); ++i)
                        {
                            auto &a = tracks[i - 1], &b = tracks[i];
                            float edge = columns ? (a.x + a.width + b.x) / 2 : (a.y + a.height + b.y) / 2;
                            if (std::abs((columns ? p.x : p.y) - edge) <= 4)
                            {
                                gesture = Gesture {.stamp    = input.stamp,
                                                   .start    = p,
                                                   .node     = design_node,
                                                   .boundary = i,
                                                   .columns  = columns};
                                return;
                            }
                        }
                    }
                }
            }
            gesture = Gesture {input.stamp, p, viewport->scroll(), id, input.handle, pan, box, palette, false, copy};
            if (id && mounted.contains(id))
            {
                if (const auto *original = find(mounted.at(id)))
                {
                    gesture->grab_offset = {p.x - original->bounds.x, p.y - original->bounds.y};
                }
            }
            return;
        }
        if (!gesture || gesture->palette != palette)
        {
            return;
        }
        auto g = *gesture;
        if (g.stamp.revision != input.stamp.revision || g.stamp.dependencies != input.stamp.dependencies ||
            input.stamp.frame < g.stamp.frame)
        {
            cancel_drag();
            note("画布已更新，拖动已取消");
            return;
        }
        g.stamp        = input.stamp;
        gesture->stamp = input.stamp;
        float dx = p.x - g.start.x, dy = p.y - g.start.y;
        if (!g.moved && std::abs(dx) + std::abs(dy) < 4)
        {
            if (e.kind == K::Up)
            {
                cancel_drag();
                if (g.node && !g.box && !g.boundary && g.handle == PreviewHandle::None)
                {
                    if (g.duplicate || design_node != g.node || selected.size() != 1 || selected.front() != g.node)
                    {
                        pick_design(g.node, g.duplicate);
                    }
                }
            }
            return;
        }
        gesture->moved = true;
        if (e.kind == K::Move)
        {
            update_drag_scroll(input, palette);
        }
        const bool release = e.kind == K::Up;
        if (release)
        {
            cancel_drag();
        }
        if (g.boundary)
        {
            auto  grid      = canvas_layout(mounted.at(g.node));
            auto *container = canvas_node(mounted.at(g.node));
            if (!grid || !container)
            {
                return;
            }
            const auto &bounds = g.columns ? grid->columns : grid->rows;
            const auto &a = bounds[g.boundary - 1], &b = bounds[g.boundary];
            auto        scale        = g.columns ? grid->local_scale.x : grid->local_scale.y;
            auto        total        = (g.columns ? a.width + b.width : a.height + b.height) / scale;
            auto        declarations = g.columns ? container->columns : container->rows;
            if (g.boundary >= declarations.size())
            {
                note("请先声明自动生成的轨道");
                return;
            }
            const auto &left = declarations[g.boundary - 1], &right = declarations[g.boundary];
            const float lower = std::max(left.minimum, total - right.maximum.value_or(total));
            const float upper = std::min(left.maximum.value_or(total), total - right.minimum);
            auto        first = std::clamp(std::round((g.columns ? a.width + dx : a.height + dy) / scale), lower,
                                           std::max(lower, upper));
            auto        other = total - first;
            if (!release)
            {
                auto line = grid->content;
                if (g.columns)
                {
                    line.x     = a.x + first * scale;
                    line.width = 2;
                }
                else
                {
                    line.y      = a.y + first * scale;
                    line.height = 2;
                }
                (void)canvas_outline(line, input.stamp);
                take(design_status->set_text(std::format("第 {}、{} {}    {:.0f} / {:.0f} dp", g.boundary,
                                                         g.boundary + 1, g.columns ? "列" : "行", first, other)));
                report = true;
                return;
            }
            std::vector<GridTrack> next(declarations.begin(), declarations.end());
            auto                  &before = next[g.boundary - 1], &after = next[g.boundary];
            before.unit = after.unit = GridUnit::Pixel;
            before.value             = first;
            after.value              = other;
            auto doc                 = take(projection->candidate(index.files[*active]));
            if (auto status = edit_tracks(*doc, doc->revision(), g.node, g.columns, std::move(next)); !status)
            {
                note(status.error().message);
                return;
            }
            commit_design(doc->text(), g.node);
            return;
        }
        if (g.box)
        {
            Rect box {std::min(p.x, g.start.x), std::min(p.y, g.start.y), std::abs(dx), std::abs(dy)};
            if (!release)
            {
                (void)canvas_outline(box, input.stamp);
                return;
            }
            std::vector<size_t> hits;
            for (auto [id, mount] : mounted)
            {
                auto view = find(mount);
                if (canvas_blocked.contains(id) || !view || !view->has_layout || !src->nodes[id - 1].parent)
                {
                    continue;
                }
                auto r = view->bounds;
                if (r.width > 0 && r.height > 0 && r.x >= box.x && r.y >= box.y && r.x + r.width <= box.x + box.width &&
                    r.y + r.height <= box.y + box.height &&
                    std::ranges::none_of(hits,
                                         [&](auto ancestor)
                                         {
                                             return src->nodes[ancestor - 1].declaration.end >=
                                                    src->nodes[id - 1].declaration.end;
                                         }))
                {
                    hits.push_back(id);
                }
            }
            if (!hits.empty())
            {
                pick_design(hits.front());
                selected = std::move(hits);
                decorate();
            }
            return;
        }
        if (!palette && (!g.node || canvas_blocked.contains(g.node)))
        {
            return;
        }
        if (g.node && (definition || std::ranges::count(hit_nodes, g.node,
                                                        [](const auto &pair)
                                                        {
                                                            return pair.second;
                                                        }) != 1))
        {
            if (release)
            {
                note("组件实例或重复挂载的声明请从定义处编辑");
            }
            return;
        }
        auto view = find(viewport->id());
        if (!view || !view->bounds.contains(p))
        {
            if (release)
            {
                cancel_drag();
            }
            return;
        }
        auto   item   = g.node ? find(mounted.at(g.node)) : nullptr;
        bool   resize = g.handle != PreviewHandle::None;
        size_t parent = resize ? src->nodes[g.node - 1].parent : locate(canvas_hit(p));
        if (!resize && parent)
        {
            auto &hit  = src->nodes[parent - 1];
            auto  info = describe_ui_control(TypeDB::instance().snapshot(), hit.type);
            if (parent == g.node || !info || info->content_shape == UiContentShape::None ||
                (mounted.contains(parent) && !canvas_layout(mounted.at(parent))))
            {
                parent = hit.parent;
            }
        }
        if (!parent || !mounted.contains(parent))
        {
            if (release)
            {
                note("目标没有可编辑的父容器");
            }
            return;
        }
        auto geometry = canvas_layout(mounted.at(parent));
        if (!geometry || geometry->stamp != g.stamp || (!resize && !geometry->clip.contains(p)))
        {
            if (release)
            {
                note("请放在可见的容器内容区域内");
            }
            return;
        }
        auto     &layout = *geometry;
        auto      scale  = layout.local_scale;
        Placement place {parent};
        place.duplicate = g.duplicate;
        Rect box        = layout.content;
        auto value      = [&](str name, float v)
        {
            place.attributes.emplace_back(name, std::format("{:.0f}", std::max(0.f, v)));
        };
        if (layout.flow == Flow::Grid)
        {
            auto col = track(layout.columns, p), row = track(layout.rows, p);
            if (!col || !row)
            {
                if (release)
                {
                    note("请放在有效网格内");
                }
                return;
            }
            if (resize)
            {
                Point start {item->bounds.x + .1f, item->bounds.y + .1f};
                auto  x = track(layout.columns, start), y = track(layout.rows, start);
                if (!x || !y || *col < *x || *row < *y)
                {
                    if (release)
                    {
                        note("无法确定有效的网格跨度");
                    }
                    return;
                }
                if (g.handle != PreviewHandle::Bottom)
                {
                    value("Grid.ColumnSpan", *col - *x + 1);
                }
                if (g.handle != PreviewHandle::Right)
                {
                    value("Grid.RowSpan", *row - *y + 1);
                }
                box = {layout.columns[*x].x, layout.rows[*y].y,
                       layout.columns[*col].x + layout.columns[*col].width - layout.columns[*x].x,
                       layout.rows[*row].y + layout.rows[*row].height - layout.rows[*y].y};
            }
            else
            {
                auto cols = item ? item->layout.column_span : 1u, rows = item ? item->layout.row_span : 1u;
                if (cols > layout.columns.size() || rows > layout.rows.size())
                {
                    cancel_drag();
                    note("目标网格无法容纳当前跨度");
                    return;
                }
                *col = std::min(*col, unsigned(layout.columns.size() - cols));
                *row = std::min(*row, unsigned(layout.rows.size() - rows));
                value("Grid.Column", *col);
                value("Grid.Row", *row);
                auto right = layout.columns[*col + cols - 1], bottom = layout.rows[*row + rows - 1];
                box = {layout.columns[*col].x, layout.rows[*row].y, right.x + right.width - layout.columns[*col].x,
                       bottom.y + bottom.height - layout.rows[*row].y};
            }
        }
        else if (resize)
        {
            box     = item->bounds;
            auto &l = item->layout;
            if (g.handle != PreviewHandle::Bottom)
            {
                float w   = std::clamp((box.width + dx) / scale.x, l.min_width, l.max_width.value_or(1e6f));
                box.width = w * scale.x;
                value("Width", w);
            }
            if (g.handle != PreviewHandle::Right)
            {
                float h    = std::clamp((box.height + dy) / scale.y, l.min_height, l.max_height.value_or(1e6f));
                box.height = h * scale.y;
                value("Height", h);
            }
        }
        else if (layout.flow == Flow::Canvas)
        {
            auto margin = item ? item->layout.margin : Thickness {};
            auto x      = std::max(margin.left, (p.x - layout.content.x - (item ? g.grab_offset.x : 0)) / scale.x);
            auto y      = std::max(margin.top, (p.y - layout.content.y - (item ? g.grab_offset.y : 0)) / scale.y);
            box         = {layout.content.x + x * scale.x, layout.content.y + y * scale.y,
                           item ? item->bounds.width : 80 * scale.x, item ? item->bounds.height : 32 * scale.y};
            if (!Platform::has_flag(e.modifiers, Platform::ModifierFlags::Shift))
            {
                float sx = 5, sy = 5;
                for (auto &node : src->nodes)
                {
                    if (node.parent != parent || node.id == g.node || !mounted.contains(node.id))
                    {
                        continue;
                    }
                    if (auto other = find(mounted.at(node.id)))
                    {
                        auto r = other->bounds;
                        for (float f : {0.f, .5f, 1.f})
                        {
                            auto dx = r.x - box.x + (r.width - box.width) * f,
                                 dy = r.y - box.y + (r.height - box.height) * f;
                            if (std::abs(dx) < std::abs(sx))
                            {
                                sx = dx;
                            }
                            if (std::abs(dy) < std::abs(sy))
                            {
                                sy = dy;
                            }
                        }
                    }
                }
                if (sx != 5)
                {
                    x = std::max(0.f, x + sx / scale.x);
                }
                if (sy != 5)
                {
                    y = std::max(0.f, y + sy / scale.y);
                }
            }
            x = std::round(std::max(0.f, x - margin.left));
            y = std::round(std::max(0.f, y - margin.top));
            value("Canvas.X", x);
            value("Canvas.Y", y);
            box.x = layout.content.x + (x + margin.left) * scale.x;
            box.y = layout.content.y + (y + margin.top) * scale.y;
        }
        else if (layout.flow == Flow::Row || layout.flow == Flow::Column || layout.flow == Flow::Scroll)
        {
            bool row   = layout.flow == Flow::Row;
            place.slot = 0;
            for (auto &sibling : src->nodes)
            {
                if (sibling.parent == parent && (g.duplicate || sibling.id != g.node))
                {
                    if (!mounted.contains(sibling.id))
                    {
                        cancel_drag();
                        note("无法定位同级控件");
                        return;
                    }
                    auto *other = find(mounted.at(sibling.id));
                    if (!other || !other->has_layout)
                    {
                        cancel_drag();
                        return;
                    }
                    auto r = other->bounds;
                    if (row ? p.x < r.x + r.width / 2 : p.y < r.y + r.height / 2)
                    {
                        if (row)
                        {
                            box.x = r.x;
                        }
                        else
                        {
                            box.y = r.y;
                        }
                        break;
                    }
                    ++place.slot;
                    if (row)
                    {
                        box.x = r.x + r.width;
                    }
                    else
                    {
                        box.y = r.y + r.height;
                    }
                }
            }
            if (row)
            {
                box.width = 3;
            }
            else
            {
                box.height = 3;
            }
        }
        else if (layout.flow != Flow::Content)
        {
            cancel_drag();
            note("此布局不能直接按指针位置排序");
            return;
        }
        if (release)
        {
            log_preview("drag_drop", {
                                         {"parent", place.parent},
                                         {"moving", g.node      }
            });
            drop(place, g.node);
            return;
        }
        guides->origin  = {view->bounds.x, view->bounds.y};
        guides->active  = true;
        guides->clip    = layout.clip;
        guides->parent  = layout.content;
        guides->outline = box;
        guides->siblings.clear();
        float nearest = std::numeric_limits<float>::infinity();
        for (auto &sibling : src->nodes)
        {
            if (sibling.parent == parent && sibling.id != g.node && mounted.contains(sibling.id))
            {
                if (auto other = find(mounted.at(sibling.id)))
                {
                    const auto r = other->bounds;
                    guides->siblings.push_back(r);
                    float dx = std::max(r.x - box.x - box.width, box.x - r.x - r.width);
                    float dy = std::max(r.y - box.y - box.height, box.y - r.y - r.height);
                    if (dx >= 0 && dy <= 0)
                    {
                        nearest = std::min(nearest, dx / scale.x);
                    }
                    if (dy >= 0 && dx <= 0)
                    {
                        nearest = std::min(nearest, dy / scale.y);
                    }
                }
            }
        }
        guides->request_redraw();
        (void)canvas_outline(box, input.stamp);
        auto       &target    = src->nodes[parent - 1];
        const auto &container = find(mounted.at(parent))->layout;
        auto        sides     = [](Thickness t)
        {
            if (t.left == t.right && t.top == t.bottom && t.left == t.top)
            {
                return std::format("{}", t.left);
            }
            return std::format("{},{},{},{}", t.left, t.top, t.right, t.bottom);
        };
        take(design_status->set_text(
            std::format("{} {}  {}内距 {}  外距 {}  间距 {}  四边 {:.0f}/{:.0f}/{:.0f}/{:.0f} dp · {:.0f} × {:.0f} dp",
                        resize        ? "调整"
                        : g.duplicate ? "复制到"
                                      : "放入",
                        target.name.empty() ? target.type : target.name,
                        std::isfinite(nearest) ? std::format("相邻 {:.0f}  ", nearest) : str {},
                        sides(container.padding), item ? sides(item->layout.margin) : "—", container.gap,
                        (box.x - layout.content.x) / scale.x, (box.y - layout.content.y) / scale.y,
                        (layout.content.x + layout.content.width - box.x - box.width) / scale.x,
                        (layout.content.y + layout.content.height - box.y - box.height) / scale.y, box.width / scale.x,
                        box.height / scale.y)));
        report = true;
    }
} // namespace StudioProject
