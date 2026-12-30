#include "design_library.hpp"
#include "toolbox.hpp"
#include "workbench.hpp"
#include "canvas_protocol.hpp"
#include "session_edit.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <algorithm>
#include "profile.hpp"

namespace StudioProject
{
    using namespace StudioUi;

    void Workbench::remember_canvas()
    {
        if (designing && active && !restore_canvas &&
            ((canvas_ready && design_file == active) ||
             (preview && preview->page == index.files[*active].name && preview->texture_serial && canvas->visible())))
        {
            auto &tab         = tabs.at(*active);
            tab.canvas_scroll = viewport->scroll();
            tab.canvas_zoom   = viewport->zoom();
        }
    }

    void Workbench::toggle_design()
    {
        select_view(!designing, false, true);
    }

    void Workbench::select_view(bool design, bool full, bool remember)
    {
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (design && (!active || !index.files[*active].page()))
        {
            note("请先打开设计文档");
            return;
        }
        if (remember && active)
        {
            tabs.at(*active).view = !design ? Tab::View::Code : full ? Tab::View::Canvas : Tab::View::Split;
        }
        if (designing == design && canvas_only == full)
        {
            return;
        }
        if (designing != design)
        {
            remember_canvas();
            restore_canvas = design;
        }
        cancel_drag();
        cancel_inline_text();
        canvas_only = design && full;
        sync_panels();
        for (auto button : {canvas_view, split_view, code_view})
        {
            const bool current = button == (full ? canvas_view : design ? split_view : code_view);
            take(button->set_style(current
                                       ? StylePatch {.foreground = colors.info_text, .background = colors.info_surface}
                                       : StylePatch {}));
        }
        if (designing == design)
        {
            if (!inspecting)
            {
                toggle_panel("properties");
            }
            metrics_pending = report = true;
            window.focus(structure->id());
            return;
        }
        if (!designing)
        {
            restore_outline = outlining;
            if (outlining)
            {
                take(workspace->hide("main", {"outline"}));
            }
            take(design_surface->set_visibility(Visibility::Visible));
            take(window.set_preview_scope(
                canvas->id(),
                {.foreground = colors.text, .border = colors.border, .accent = colors.accent, .font_size = 15}));
            take(window.set_design_mode(false));
            take(design_button->set_style({.foreground = colors.info_text, .background = colors.info_surface}));
            if (!inspecting)
            {
                toggle_panel("properties");
            }
        }
        else
        {
            if (restore_outline)
            {
                take(workspace->show("outline"));
            }
            cancel_extract();
            projection.reset();
            take(canvas_highlight(0));
            take(window.set_design_mode(false));
            take(window.set_preview_scope(0, {}));
            take(design_surface->set_visibility(Visibility::Collapsed));
            take(design_button->set_style({}));
            if (active)
            {
                window.focus(tabs.at(*active).editor->id());
            }
        }
        designing = !designing;
        if (designing)
        {
            take(workspace->show("design-tools"));
            take(dock->select("design-tools"));
        }
        else if (design_tools.docked)
        {
            take(workspace->hide("main", {"design-tools"}));
        }
        pending_attribute_focus.clear();
        properties->clear_target();
        grid_node.reset();
        for (auto *part : {source_header, source_footer})
        {
            take(part->set_visibility(designing ? Visibility::Collapsed : Visibility::Visible));
        }
        for (auto *part : {selection_header, selection_footer})
        {
            take(part->set_visibility(designing ? Visibility::Visible : Visibility::Collapsed));
        }
        if (!designing)
        {
            update_property_view();
        }
        inspected.reset();
        design_tree = {};
        design_file.reset();
        note(designing ? "设计模式    选择控件或添加子项" : "源码模式");
    }

    void Workbench::catalog()
    {
        const auto types = TypeDB::instance().snapshot();
        LookupSpec options;
        for (auto &type : ui_control_names(types))
        {
            type      = type.substr(type.find_last_of(".:") + 1);
            auto info = describe_ui_control(types, type);
            if (!info || !info->creatable)
            {
                continue;
            }
            str category = favorites.contains(type)                                    ? "收藏"
                           : type.contains("Button")                                   ? "按钮"
                           : info->item_type || type == "TabItem" || type == "MenuBar" ? "集合"
                           : info->content_shape == UiContentShape::Sequence           ? "布局"
                           : info->content_shape == UiContentShape::Single             ? "容器"
                           : type.contains("Box") || type.contains("Slider")           ? "输入"
                                                                                       : "控件";
            options.entries.push_back({type, type, category + "  " + type});
        }
        for (auto &[name, preset] : templates)
        {
            options.entries.push_back({name, name, "模板  " + name});
        }
        for (auto &[name, tool] : data_tools)
        {
            options.entries.push_back({name, name, "模型  " + name});
        }
        if (design_library_ui)
        {
            for (const auto &item : design_library_ui->items)
            {
                if (item.component)
                {
                    const str key = "component:" + item.file + ":" + item.name;
                    options.entries.push_back({key, key, "项目组件  " + item.name + " · " + item.file});
                }
            }
        }
        std::ranges::sort(options.entries,
                          [this](auto &a, auto &b)
                          {
                              if (favorites.contains(a.stable_key) != favorites.contains(b.stable_key))
                              {
                                  return favorites.contains(a.stable_key);
                              }
                              return a.fallback_label < b.fallback_label;
                          });
        take(toolbox->set_options(std::move(options)));
        if (toolbox->selection().empty())
        {
            take(toolbox->set_selection({
                {"Button", str("Button")}
            }));
        }
        take(favorite->set_text(favorites.contains(toolbox->selection().front().key) ? "取消收藏" : "收藏"));
    }

    void Workbench::mount_design()
    {
        using namespace NativeDesigner;
        auto config = take(StudioProfile::read(root, std::filesystem::u8path(index.files[*active].name)));
        PreviewSettingsInput input;
        input.width    = config.contains("width") ? config["width"].dump() : "640";
        input.height   = config.contains("height") ? config["height"].dump() : "360";
        input.language = config.value("language", input.language);
        StudioProfile::apply_sample(config, sample_mode);
        StudioProfile::model_resources(input, config);
        const auto night  = preview_dark.value_or(config.value("dark", dark));
        input.language    = preview_language.value_or(input.language);
        const auto values = take(StudioProfile::resources(root, config, input.language, night));
        input.resources   = values.dump();
        data_tools.clear();
        if (config.contains("bindings"))
        {
            auto      &schema   = config.at("bindings");
            const auto fields   = schema.value("fields", StudioProfile::Json::object());
            const auto commands = schema.value("commands", StudioProfile::Json::object());
            const auto model    = schema.value("root", str("script"));
            str        form;
            for (auto &[path, spec] : fields.items())
            {
                if (!StudioProfile::binding_issue(path, spec, values).empty())
                {
                    continue;
                }
                const auto type  = spec.at("type").get<str>();
                const auto label = spec.value("label", path.substr(path.find('.') + 1));
                if (type == "items")
                {
                    auto sequence = path == "script.Items" ? "script.rows" : path;
                    str  row      = "TextBlock { Text: row.title; Height: 30; Wrap: false; ScrollOnOverflow: true; }";
                    if (spec.contains("select"))
                    {
                        row = "Button { MinWidth: 0; Height: 34; on Click { " + model + "." +
                              spec.at("select").get<str>() +
                              "(row.key) } "
                              "TextBlock { Text: row.title; Wrap: false; ScrollOnOverflow: true; "
                              "VerticalAlignment: \"Center\"; IsHitTestVisible: false; } }";
                    }
                    data_tools["列表 " + label] = {"Scroll", "Height: 116; Gap: 4;\nrepeat row in " + sequence +
                                                                 " key row.key {\n    " + row + "\n}"};
                }
                else if (spec.value("role", "") == "series")
                {
                    data_tools["图表 " + label] = {
                        "CartesianChart", "Height: 168; LegendPlacement: \"OutsideRight\"; Series: " + path + ";"};
                }
                else if (type == "string" && spec.value("writable", false))
                {
                    auto setter = spec.value("setter", str {});
                    str  body;
                    if (setter.empty() && path.starts_with("script."))
                    {
                        body = "Text: bind(" + path + ");";
                    }
                    else if (commands.contains(setter) && commands.at(setter) == StudioProfile::Json::array({"string"}))
                    {
                        body = "Text: " + path + "; CompleteOnEnter: true; on EditCompleted { " + model + "." + setter +
                               "(arg0) }";
                    }
                    else
                    {
                        continue;
                    }
                    if (fields.contains("script.canEdit") && fields.at("script.canEdit").at("type") == "bool")
                    {
                        body = "IsEnabled: script.canEdit; " + body;
                    }
                    form +=
                        "\nRow { Height: 36; Gap: 8;\n    TextBlock { Width: 106; VerticalAlignment: \"Center\"; Wrap: "
                        "false; ScrollOnOverflow: true; Text: " +
                        StudioProfile::Json(label).dump() + "; }\n    TextBox { Flex: 1; " + body + " }\n}";
                }
            }
            if (!form.empty())
            {
                data_tools["可编辑表单"] = {"Panel", "Gap: 6;" + form};
            }
        }
        catalog();
        auto spec = take(parse_preview_settings(input));
        take(canvas->set_layout({.width = float(spec.width), .height = float(spec.height)}));
        take(native_canvas->set_layout({.width = float(spec.width), .height = float(spec.height)}));
        take(canvas->set_visibility(Visibility::Visible));
        if (!settings.host.empty() && (!preview || !preview->editing))
        {
            take(mount_message->set_text("项目原生宿主尚未启动。点击“编辑”或“运行”显式启动受信任的独立进程。"));
            take(mount_message->set_visibility(Visibility::Visible));
            return;
        }
        if (preview && preview->editing)
        {
            map_canvas();
        }
        else
        {
            start_preview(false, true, true);
        }
    }

    bool Workbench::current_design() const
    {
        return designing && active && design_file == active && !edited && projection &&
               index.files[*active].session.document()->revision() == design_revision && !window.has_text_composition();
    }

    void Workbench::refresh_structure()
    {
        auto &file   = index.files[*active];
        auto  source = file.session.document()->snapshot();
        tree_rows.clear();
        tree_keys.clear();
        std::vector<str> names;
        if (source)
        {
            const auto &tab    = tabs.at(*active);
            const auto &folded = tab.folded;
            canvas_blocked.clear();
            tree_keys.resize(source->nodes.size() + 1);
            std::vector<size_t>                      depth(tree_keys.size());
            std::vector<bool>                        hidden(tree_keys.size());
            std::map<std::pair<size_t, str>, size_t> counts;
            std::set<size_t>                         definitions;
            for (auto &symbol : file.symbols)
            {
                if (symbol.target)
                {
                    definitions.insert(symbol.range.begin);
                }
            }
            for (auto &node : source->nodes)
            {
                auto id    = node.id;
                auto token = node.type + ":" + node.name;
                if (node.name.empty())
                {
                    token += std::to_string(++counts[{node.parent, node.type}]);
                }
                tree_keys[id]     = (node.parent ? tree_keys[node.parent] : node.component) + "/" + token;
                const bool locked = tab.canvas_locked.contains(tree_keys[id]);
                const bool masked = tab.canvas_hidden.contains(tree_keys[id]);
                if (locked || masked || canvas_blocked.contains(node.parent))
                {
                    canvas_blocked.insert(id);
                }
                depth[id]  = node.parent ? depth[node.parent] + 1 : 0;
                hidden[id] = hidden[node.parent] || folded.contains(tree_keys[node.parent]);
                if (hidden[id])
                {
                    continue;
                }
                auto caption = node.name.empty() ? node.type : node.name + " · " + node.type;
                if (node.dynamic)
                {
                    caption += "  动态只读";
                }
                else if (!file.session.path())
                {
                    caption += "  只读";
                }
                if (definitions.contains(node.type_range.begin))
                {
                    caption += "  实例";
                }
                if (locked)
                {
                    caption += "  画布锁定";
                }
                if (masked)
                {
                    caption += "  画布隐藏";
                }
                names.push_back(caption);
                tree_rows.push_back({id, depth[id], node.type, node.name, caption,
                                     id < source->nodes.size() && source->nodes[id].parent == id,
                                     folded.contains(tree_keys[id]), definitions.contains(node.type_range.begin),
                                     node.dynamic, !file.session.path(), locked, masked});
            }
        }
        populate(*structure, std::move(names));
    }

    void Workbench::reveal_structure()
    {
        auto it = std::ranges::find(tree_rows, design_node, &StructureRow::node);
        if (it == tree_rows.end())
        {
            auto source = index.files[*active].session.document()->snapshot();
            for (auto id = source->nodes.at(design_node - 1).parent; id; id = source->nodes.at(id - 1).parent)
            {
                tabs.at(*active).folded.erase(tree_keys.at(id));
            }
            refresh_structure();
            schedule_checkpoint();
            note(std::format("控件树    {} 行", tree_rows.size()));
            it = std::ranges::find(tree_rows, design_node, &StructureRow::node);
        }
        auto             row = it - tree_rows.begin();
        std::vector<str> keys;
        for (auto i = selected.rbegin(); i != selected.rend() && keys.size() < 255; ++i)
        {
            if (*i != design_node)
            {
                auto found = std::ranges::find(tree_rows, *i, &StructureRow::node);
                if (found != tree_rows.end())
                {
                    keys.push_back(std::to_string(found - tree_rows.begin()));
                }
            }
        }
        keys.push_back(std::to_string(row));
        take(structure->set_selected_keys(std::move(keys)));
        take(structure->reveal(row));
    }

    void Workbench::fold_structure(size_t id, bool fold)
    {
        if (!current_design() || !id)
        {
            return;
        }
        auto it = std::ranges::find(tree_rows, id, &StructureRow::node);
        if (it == tree_rows.end())
        {
            return;
        }
        auto source = index.files[*active].session.document()->snapshot();
        if (!it->branch || it->folded == fold)
        {
            auto next = fold ? source->nodes[id - 1].parent : (it->branch ? id + 1 : 0);
            if (next)
            {
                pick_design(next);
            }
            return;
        }
        auto &folded = tabs.at(*active).folded;
        if (fold)
        {
            folded.insert(tree_keys[id]);
        }
        else
        {
            folded.erase(tree_keys[id]);
        }
        refresh_structure();
        if (std::ranges::find(tree_rows, design_node, &StructureRow::node) == tree_rows.end())
        {
            pick_design(id);
        }
        else
        {
            reveal_structure();
        }
        window.focus(structure->id());
        schedule_checkpoint();
        note(std::format("控件树    {} 行", tree_rows.size()));
    }

    void Workbench::sync_design_layout()
    {
        auto *destination = designing && active ? tabs.at(*active).design_slot : design_storage;
        if (design_parent != destination)
        {
            if (auto moved = design_parent->move_child(design_surface->id(), *destination); !moved)
            {
                note(moved.error().message);
                return;
            }
            design_parent = destination;
        }
        for (auto &[id, tab] : tabs)
        {
            const bool canvas = designing && active == id;
            take(tab.body->set_grid_rows({canvas ? GridTrack::star(3) : GridTrack::pixels(0),
                                          canvas && canvas_only ? GridTrack::pixels(0) : GridTrack::star(2)}));
            take(tab.source->set_visibility(canvas && canvas_only ? Visibility::Collapsed : Visibility::Visible));
        }
    }

    void Workbench::sync_design()
    {
        if (!active)
        {
            toggle_design();
            return;
        }
        if (edited)
        {
            return;
        }
        auto &doc    = *index.files[*active].session.document();
        auto  source = doc.snapshot();
        if (design_file != active || design_revision != doc.revision())
        {
            const bool retained_frame = preview && preview->editing && preview->page == index.files[*active].name &&
                                        preview->texture_serial && preview->frame && canvas->visible();
            remember_canvas();
            if (retained_frame)
            {
                native_canvas->set_connected(false);
                take(native_canvas->set_text_input({}));
            }
            cancel_drag();
            cancel_extract();
            take(mount_message->set_visibility(Visibility::Collapsed));
            design_file     = active;
            design_revision = doc.revision();
            design_node     = 0;
            definition.reset();
            selected.clear();
            design_tree = {};
            attributes.clear();
            filter_attributes();
            mounted.clear();
            hit_nodes.clear();
            canvas_ready = false;
            take(canvas_highlight(0));
            if (!retained_frame)
            {
                take(canvas->set_visibility(Visibility::Collapsed));
            }
            take(component_bar->set_visibility(Visibility::Collapsed));
            for (auto *button : {insert_node, delete_node, move_up, move_down, definition_button, extract_button})
            {
                take(button->set_enabled(false));
            }
            refresh_structure();
            projection  = std::make_unique<DesignSnapshot>();
            auto staged = projection->stage(index);
            report      = true;
            if (!staged)
            {
                projection.reset();
                take(mount_message->set_text((retained_frame ? "更新失败，保留上次有效画面\n" : "") +
                                             staged.error().message));
                take(mount_message->set_visibility(Visibility::Visible));
                take(design_status->set_text(staged.error().message));
                return;
            }
            try
            {
                mount_design();
            }
            catch (const std::exception &e)
            {
                take(canvas->set_visibility(Visibility::Collapsed));
                str  reason = e.what();
                auto pos    = reason.find(" [file:");
                if (pos != str::npos)
                {
                    reason.resize(pos);
                }
                take(mount_message->set_text("外部画布无法挂载当前页面\n" + reason +
                                             "\n\n按 F7 使用项目预览宿主。仍可在左侧选择静态声明并编辑源码。"));
                take(mount_message->set_visibility(Visibility::Visible));
                take(design_status->set_text("挂载失败 · F7 项目宿主    " + reason));
            }
        }
        if (!source || !projection || source->nodes.empty())
        {
            return;
        }
        auto       selection        = tabs.at(*active).editor->buffer().selection();
        const auto at               = take(doc.raw_offset(std::min(selection.anchor, selection.caret)));
        const auto target_component = preview_component(index.files[*active], true);
        size_t     current          = 1;
        for (const auto &node : source->nodes)
        {
            if (!node.parent && node.component == target_component)
            {
                current = node.id;
                break;
            }
        }
        for (auto &node : source->nodes)
        {
            if (node.declaration.begin <= at && at < node.declaration.end)
            {
                current = node.id;
            }
        }
        for (auto &component : source->components)
        {
            if (component.name_range.begin <= at && at <= component.name_range.end)
            {
                for (auto &node : source->nodes)
                {
                    if (node.component == component.name)
                    {
                        current = node.id;
                        break;
                    }
                }
            }
        }
        if (canvas_ready && preview && !canvas_running() && target_component != preview->component)
        {
            preview_retarget = true;
            canvas_ready     = false;
            return;
        }
        if (current != design_node)
        {
            if (!keep_selection.empty() && keep_selection.front() == current)
            {
                selected = std::move(keep_selection);
            }
            keep_selection.clear();
            if (selected.empty() || selected.front() != current)
            {
                attribute_name.clear();
                selected = {current};
            }
            design_node = current;
            decorate();
        }
        if (!pending_attribute_focus.empty() && properties->state() != InspectorState::Loading)
        {
            const auto target = std::exchange(pending_attribute_focus, {});
            if (!properties->focus_editor(target))
            {
                note("属性暂不可编辑，请检查筛选和折叠状态");
            }
        }
        sync_attribute_focus();
        const auto stamp = canvas_stamp();
        if (metrics_pending && canvas_ready && !gesture && stamp.frame && stamp.revision == design_revision &&
            stamp.dependencies == design_generation)
        {
            // The previous page's extent cannot be used to clamp a restored offset.
            if (restore_canvas)
            {
                restore_canvas = false;
                auto &tab      = tabs.at(*active);
                if (tab.canvas_zoom != viewport->zoom() || tab.canvas_scroll != viewport->scroll())
                {
                    take(viewport->change_view(tab.canvas_scroll, tab.canvas_zoom));
                    take(zoom_label->set_text(std::format("{:.0f}%", tab.canvas_zoom * 100)));
                    report = true;
                    return;
                }
            }
            measure_selection();
        }
    }

    void Workbench::decorate()
    {
        sync_selection_path();
        auto &file = index.files[*active];
        auto  src  = file.session.document()->snapshot();
        auto &node = src->nodes.at(design_node - 1);
        reveal_structure();
        const bool writable = file.session.path() && !node.dynamic && !canvas_running();
        const bool movable  = writable && node.parent && selected.size() == 1;
        take(delete_node->set_enabled(writable && node.parent));
        take(move_up->set_enabled(movable && node.id > node.parent + 1));
        take(move_down->set_enabled(movable && std::ranges::any_of(src->nodes,
                                                                   [&](auto &n)
                                                                   {
                                                                       return n.parent == node.parent && n.id > node.id;
                                                                   })));
        bool insert = false;
        if (writable && !toolbox->selection().empty())
        {
            auto copy = projection->candidate(file);
            auto type = toolbox->selection().front().key;
            if (data_tools.contains(type))
            {
                type = data_tools.at(type).type;
            }
            else if (type.starts_with("component:"))
            {
                type = "Control";
            }
            else if (templates.contains(type))
            {
                type = templates.at(type).type;
            }
            insert = copy && (*copy)
                                 ->check_insert_child(TypeDB::instance().snapshot(), (*copy)->revision(), node.id, type)
                                 .has_value();
        }
        take(insert_node->set_enabled(insert));
        take(extract_button->set_enabled(movable));
        if (canvas_ready)
        {
            take(canvas_visual_state(0));
            std::vector<NodeId> highlight;
            for (auto id : selected)
            {
                for (auto [view, source] : hit_nodes)
                {
                    if (id == source && !canvas_blocked.contains(id) && highlight.size() < 256)
                    {
                        highlight.push_back(view);
                    }
                }
            }
            bool unique = highlight.size() == 1 && !std::ranges::any_of(file.symbols,
                                                                        [&](auto &s)
                                                                        {
                                                                            return s.range == node.type_range &&
                                                                                   s.target.has_value();
                                                                        });
            take(canvas_selection(highlight,
                                  movable && unique ? PreviewResizeHandles::Size : PreviewResizeHandles::None));
            take(design_status->set_text(str(canvas_running() ? "运行 · 属性    " : "编辑    ") + node.type + "  " +
                                         node.name +
                                         (canvas_blocked.contains(design_node) ? "    画布交互已停用" : "") +
                                         (node.dynamic ? "    动态结构只读" : "")));
            metrics_pending = true;
        }
        else
        {
            take(design_status->set_text("源码    " + node.type + "  " + node.name +
                                         (node.dynamic ? "    动态结构只读" : "")));
        }
        component_info(true);
        refresh_attributes();
        auto        gap       = std::ranges::find(attributes, "Gap", &SelectionProperty::name);
        const auto *container = mounted.contains(design_node) ? canvas_node(mounted.at(design_node)) : nullptr;
        bool spacing = writable && selected.size() == 1 && gap != attributes.end() && !gap->locked && container &&
                       container->geometry &&
                       (container->geometry->flow == Flow::Column || container->geometry->flow == Flow::Row ||
                        container->geometry->flow == Flow::Grid || container->geometry->flow == Flow::Wrap ||
                        container->geometry->flow == Flow::UniformGrid);
        take(gap_less->set_enabled(spacing));
        take(gap_more->set_enabled(spacing));
        report = true;
    }

    void Workbench::pick_design(size_t node, bool extend, bool preserve)
    {
        if (!current_design())
        {
            return;
        }
        auto &doc = *index.files[*active].session.document();
        auto  src = doc.snapshot();
        if (!src || !node || node > src->nodes.size())
        {
            return;
        }
        if (proposed)
        {
            cancel_extract();
        }
        if (!extend)
        {
            if (node != design_node)
            {
                attribute_name.clear();
            }
            if (!preserve)
            {
                selected = {node};
            }
        }
        else if (std::erase(selected, node) && !selected.empty())
        {
            node = selected.front();
        }
        else
        {
            selected.insert(selected.begin(), node);
        }
        auto range = src->nodes[node - 1].type_range;
        if (range.begin == range.end)
        {
            range = src->nodes[node - 1].declaration;
        }
        take(tabs.at(*active).editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
        design_node = node;
        sync_selection_path();
        decorate();
    }

    void Workbench::commit_design(const str &text, size_t node, std::vector<size_t> selection)
    {
        auto &file = index.files[*active];
        if (file.session.document()->text() == text)
        {
            return;
        }
        if (!current_design() || !file.session.path())
        {
            note("文档版本已变化或新组件尚未保存");
            return;
        }
        auto &doc = *file.session.document();
        if (canvas_running())
        {
            auto candidate = UiSourceBuffer::create(text);
            if (!candidate || !StudioSession::same_structure(doc, **candidate))
            {
                note("运行模式只允许修改已有元素的属性，请先停止运行");
                return;
            }
        }
        if (preview && preview->editing && !preview->validated)
        {
            if (preview->edit)
            {
                note("请等待上一项属性修改完成");
                return;
            }
            if (!preview->ready || preview->in_flight || preview->stale || !canvas_ready)
            {
                note("请等待画布更新后再编辑");
                return;
            }
            nlohmann::json files = nlohmann::json::object();
            for (const auto &part : index.files)
            {
                if (part.page())
                {
                    files[part.name] = &part == &file ? text : part.session.document()->text();
                }
            }
            const auto request = preview->metrics.sent + 1;
            preview->edit      = Preview::Edit {*active, node, doc.revision(),
                                                request, text, selection.empty() ? selected : std::move(selection)};
            take(properties->set_enabled(false));
            take(apply_attribute->set_enabled(false));
            take(reset_attribute->set_enabled(false));
            canvas_command({
                {"op",      "validate"      },
                {"request", request         },
                {"files",   std::move(files)}
            });
            return;
        }
        auto previous = doc.snapshot();
        auto result   = replace_source(doc, design_revision, text);
        if (!result)
        {
            note(result.error().message);
            return;
        }
        auto *editor = tabs.at(*active).editor;
        take(editor->synchronize_document());
        const auto next = doc.snapshot();
        if (node == design_node && previous->nodes.size() == next->nodes.size())
        {
            const auto &before = previous->nodes.at(node - 1), &after = next->nodes.at(node - 1);
            if (before.type == after.type && before.name == after.name)
            {
                auto remember = [this](const UiSourceSnapshot &src, const UiSourceProperty &field)
                {
                    if (!field.literal)
                    {
                        return;
                    }
                    auto value =
                        std::pair {field.name, src.text.substr(field.value.begin, field.value.end - field.value.begin)};
                    std::erase(property_history, value);
                    property_history.push_front(std::move(value));
                    if (property_history.size() > 32)
                    {
                        property_history.pop_back();
                    }
                };
                for (auto &field : before.properties)
                {
                    auto found = std::ranges::find(after.properties, field.name, &UiSourceProperty::name);
                    if (found == after.properties.end() ||
                        previous->text.substr(field.value.begin, field.value.end - field.value.begin) !=
                            next->text.substr(found->value.begin, found->value.end - found->value.begin))
                    {
                        remember(*previous, field);
                    }
                }
                for (auto &field : after.properties)
                {
                    auto found = std::ranges::find(before.properties, field.name, &UiSourceProperty::name);
                    if (found == before.properties.end() ||
                        next->text.substr(field.value.begin, field.value.end - field.value.begin) !=
                            previous->text.substr(found->value.begin, found->value.end - found->value.begin))
                    {
                        remember(*next, field);
                    }
                }
            }
        }
        if (!selection.empty())
        {
            keep_selection = std::move(selection);
        }
        auto range = next->nodes.at(node - 1).type_range;
        take(editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
        edited = true;
        window.invalidate_close_approval();
        window.focus(structure->id());
    }

    void Workbench::adjust_gap(int delta)
    {
        if (!current_design() || !mounted.contains(design_node) || selected.size() != 1)
        {
            return;
        }
        auto control = canvas_node(mounted.at(design_node));
        if (!control)
        {
            return;
        }
        const float gap = std::max(0.f, control->view.layout.gap + delta);
        auto        doc = take(projection->candidate(index.files[*active]));
        if (auto result = doc->set_literal(TypeDB::instance().snapshot(),
                                           doc->revision(),
                                           design_node,
                                           "Gap",
                                           std::format("{}", gap));
            !result)
        {
            note(result.error().message);
            return;
        }
        commit_design(doc->text(), design_node);
        note(std::format("子项间距 {} dp", gap));
    }

    void Workbench::drop(const Placement &place, size_t moving)
    {
        if (!current_design() || (!moving && toolbox->selection().empty()))
        {
            return;
        }
        if (canvas_blocked.contains(place.parent) || (moving && canvas_blocked.contains(moving)))
        {
            note("锁定、隐藏或重复挂载的控件不允许拖放");
            return;
        }
        auto           doc  = take(projection->candidate(index.files[*active]));
        const auto     key  = moving ? str {} : toolbox->selection().front().key;
        auto           tool = data_tools.find(key);
        Result<size_t> id   = StudioProfile::invalid("项目组件工具已过期，请重新选择");
        if (!moving && key.starts_with("component:") && design_library_ui)
        {
            auto &u = *design_library_ui;
            auto  item =
                std::ranges::find_if(u.items,
                                     [&](const auto &item)
                                     {
                                         return item.component && key == "component:" + item.file + ":" + item.name;
                                     });
            if (item != u.items.end() &&
                index.files[item->declaration.file].session.document()->revision() == item->revision)
            {
                id = insert_library_component(*doc,
                                              TypeDB::instance().snapshot(),
                                              place.parent,
                                              index.files[*active].name,
                                              *item,
                                              u.tool_arguments[key]);
                if (id)
                {
                    id = place_node(*doc, *id, place, item->name);
                }
            }
        }
        else
        {
            id = place_node(*doc, moving, place, tool == data_tools.end() ? key : tool->second.type);
        }
        if (!id)
        {
            note(id.error().message);
            return;
        }
        if (tool != data_tools.end())
        {
            const auto &node    = doc->snapshot()->nodes.at(*id - 1);
            const auto &text    = doc->text();
            const auto  line    = text.rfind('\n', node.declaration.begin) + 1;
            const auto  indent  = text.substr(line, text.find_first_not_of(" \t", line) - line);
            const str   newline = text.contains("\r\n") ? "\r\n" : "\n";
            auto        at      = node.body.end;
            while (at > node.body.begin && std::isspace(static_cast<unsigned char>(text[at - 1])))
            {
                --at;
            }
            str body = newline + indent + "    ";
            for (auto c : tool->second.body)
            {
                if (c == '\n')
                {
                    body += newline + indent + "    ";
                }
                else
                {
                    body += c;
                }
            }
            UiSourceReplacement edit {
                {at, node.body.end},
                text.substr(at, node.body.end - at),
                body + newline + indent
            };
            if (auto status = doc->apply(doc->revision(), {&edit, 1}); !status)
            {
                note(status.error().message);
                return;
            }
            if (!doc->snapshot())
            {
                note(doc->error()->message);
                return;
            }
        }
        commit_design(doc->text(), *id, {*id});
    }

    void Workbench::request_name(bool style)
    {
        auto        src     = index.files[*active].session.document()->snapshot();
        const auto &node    = src->nodes.at(design_node - 1);
        const str   title   = style ? "新样式名称" : "控件名称";
        const str   initial = style ? (node.name.empty() ? node.type : node.name) + "Style" : node.name;
        request_text(title,
                     initial,
                     [this, style](UiSourceBuffer &doc, const str &name)
                     {
                         if (style)
                         {
                             return edit_style(doc, design_node, StyleEdit::Extract, name);
                         }
                         auto result = doc.rename_node(doc.revision(), design_node, name);
                         if (!result)
                         {
                             result.error().message =
                                 result.error().kind == ErrorKind::Conflict ? "名称已被占用" : "请输入有效的控件名";
                         }
                         return result;
                     });
        note(style ? "提取共享样式" : "重命名控件");
    }

    void Workbench::request_text(str title, str initial, std::function<Status(UiSourceBuffer &, const str &)> accept)
    {
        accept_text = std::move(accept);
        take(name_title->set_text(title));
        control_name->set_semantic_name(title);
        take(control_name->set_text(initial));
        take(name_error->set_style({.foreground = colors.secondary_text}));
        take(name_error->set_text("Enter 确认，Esc 取消"));
        take(rename_box->open_from(*structure));
        window.focus(control_name->id());
        take(control_name->select({0, initial.size()}));
    }

    void Workbench::sync_attribute_focus()
    {
        const auto path = properties->focused_path();
        if (!path.empty() && path != attribute_name)
        {
            auto it = std::ranges::find(attributes, path, &SelectionProperty::name);
            if (it != attributes.end())
            {
                attribute_index = it - attributes.begin();
                show_attribute();
            }
        }
    }

    void Workbench::change_structure(StructureEdit action)
    {
        if (!current_design() || !design_node)
        {
            return;
        }
        using E = StructureEdit;
        if (canvas_running() && action != E::Ask && action != E::Parent && action != E::Instances &&
            action != E::Definition && action != E::Copy)
        {
            note("运行模式只允许调整属性，请先停止运行");
            return;
        }
        if (action == E::Ask)
        {
            ask_assistant();
            return;
        }
        if (action == E::Remove || action == E::Cut || action == E::Duplicate)
        {
            if (std::ranges::any_of(selected,
                                    [this](size_t id)
                                    {
                                        return canvas_blocked.contains(id) ||
                                               (canvas_ready && std::ranges::count(hit_nodes, id,
                                                                                   [](const auto &pair)
                                                                                   {
                                                                                       return pair.second;
                                                                                   }) > 1);
                                    }))
            {
                note("选区包含锁定、隐藏或重复挂载的控件");
                return;
            }
        }
        auto &file = index.files[*active];
        auto  doc  = take(projection->candidate(file));
        auto  src  = doc->snapshot();
        auto &node = src->nodes.at(design_node - 1);
        if (proposed && action != E::Extract)
        {
            cancel_extract();
        }
        if (action == E::Parent)
        {
            if (node.parent)
            {
                pick_design(node.parent);
            }
            return;
        }
        if (action == E::Instances)
        {
            design_options(Options::Components, definition ? node.type : node.component);
            return;
        }
        if (action == E::Definition)
        {
            pick_design(node.id);
            follow();
            window.focus(structure->id());
            return;
        }
        if (node.dynamic || !file.session.path())
        {
            note("动态结构或尚未发布的组件只读");
            return;
        }
        if (action == E::Extract)
        {
            extract_node();
            return;
        }
        if (action == E::ApplyInput)
        {
            edit_component();
            return;
        }
        if (action == E::Insert)
        {
            if (toolbox->selection().empty())
            {
                note("请先在工具箱中选择控件");
                return;
            }
            drop({node.id}, 0);
            return;
        }
        const auto types = TypeDB::instance().snapshot();
        if (action == E::Rename || action == E::ApplyName || action == E::Wrap || action == E::Unwrap)
        {
            if (selected.size() != 1)
            {
                note("请只选择一个控件");
                return;
            }
            if (action == E::Rename)
            {
                request_name(false);
                return;
            }
            if (action == E::ApplyName)
            {
                const str name(control_name->buffer().text());
                auto      result = accept_text(*doc, name);
                if (!result)
                {
                    take(name_error->set_style({
                        .foreground = dark ? Color {1.f, .56f, .56f, 1.f}
                             : Color {.7f, .08f, .08f, 1.f}
                    }));
                    take(name_error->set_text(result.error().message));
                    note(result.error().message);
                    return;
                }
                rename_box->close();
            }
            else
            {
                auto result = action == E::Wrap ? doc->wrap_node(types, doc->revision(), node.id, "Panel")
                                                : doc->unwrap_node(types, doc->revision(), node.id);
                if (!result)
                {
                    note(result.error().message);
                    return;
                }
            }
            commit_design(doc->text(), action == E::Unwrap ? node.parent : node.id);
            return;
        }
        std::vector<str> fragments;
        if (action == E::Cut || action == E::Copy || action == E::Duplicate)
        {
            auto ids = selected;
            std::ranges::sort(ids);
            size_t end = 0;
            for (auto id : ids)
            {
                auto range = src->nodes.at(id - 1).declaration;
                if (range.begin < end)
                {
                    continue;
                }
                end       = range.end;
                auto copy = doc->copy_node(types, doc->revision(), id);
                if (!copy)
                {
                    note(copy.error().message);
                    return;
                }
                fragments.push_back(std::move(*copy));
            }
            if (action == E::Copy)
            {
                clipboard = std::move(fragments);
                note(std::format("已复制 {} 个控件", clipboard.size()));
                return;
            }
        }
        if (action == E::Remove || action == E::Cut)
        {
            if (!node.parent)
            {
                note("不能删除根控件");
                return;
            }
            // Keep the nearest surviving ancestor selected even when earlier siblings disappear.
            size_t     ancestor = node.parent;
            const auto removed  = [&](const auto &entry)
            {
                return std::ranges::any_of(selected,
                                           [&](size_t id)
                                           {
                                               auto range = src->nodes[id - 1].declaration;
                                               return entry.declaration.begin >= range.begin &&
                                                      entry.declaration.end <= range.end;
                                           });
            };
            while (ancestor && removed(src->nodes[ancestor - 1]))
            {
                ancestor = src->nodes[ancestor - 1].parent;
            }
            if (!ancestor)
            {
                note("不能删除根控件");
                return;
            }
            auto parent = ancestor - std::count_if(src->nodes.begin(), src->nodes.begin() + ancestor - 1, removed);
            auto status = doc->erase_nodes(types, doc->revision(), selected);
            if (!status)
            {
                note(status.error().message);
                return;
            }
            commit_design(doc->text(), parent);
            if (action == E::Cut && file.session.document()->text() == doc->text())
            {
                clipboard = std::move(fragments);
                note(std::format("已剪切 {} 个控件", clipboard.size()));
            }
            return;
        }
        if (action == E::Duplicate || action == E::Paste)
        {
            const auto &items  = action == E::Paste ? clipboard : fragments;
            auto        parent = action == E::Paste ? node.id : node.parent;
            if (!parent || items.empty())
            {
                note("请先复制控件，并选择目标容器");
                return;
            }
            size_t last = 0;
            for (const auto &fragment : items)
            {
                auto pasted = doc->paste_child(types, doc->revision(), parent, fragment);
                if (!pasted)
                {
                    note(pasted.error().message);
                    return;
                }
                last = *pasted;
            }
            commit_design(doc->text(), last);
            return;
        }
        if (!node.parent || selected.size() != 1)
        {
            note("请选择单个非根控件，或拖动多选控件排序");
            return;
        }
        size_t slot = 0, count = 0;
        for (auto &n : src->nodes)
        {
            if (n.parent == node.parent)
            {
                if (n.id < node.id)
                {
                    ++slot;
                }
                ++count;
            }
        }
        if ((action == E::Up && !slot) || (action == E::Down && slot + 1 == count))
        {
            return;
        }
        drop({node.parent, action == E::Up ? slot - 1 : slot + 1}, node.id);
    }
} // namespace StudioProject
