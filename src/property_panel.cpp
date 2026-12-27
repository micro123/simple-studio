#include "workbench.hpp"
#include <libsimple/native_gui/source_inspector.hpp>

namespace StudioProject
{
    using namespace StudioUi;

    static str property_group(const str &name)
    {
        if (name == "Background" || name == "Foreground" || name == "Accent" || name.starts_with("Font") ||
            name.starts_with("Border") || name == "CornerRadius" || name == "Opacity")
        {
            return "外观";
        }
        if (name == "Margin" || name == "Padding" || name == "Flex" || name == "Gap" || name.ends_with("Width") ||
            name.ends_with("Height") || name.ends_with("Alignment") || name.starts_with("Grid."))
        {
            return "布局";
        }
        if (name.starts_with("Is") || name == "Visibility" || name == "Wrap")
        {
            return "行为";
        }
        return "内容";
    }

    std::optional<SelectionProperty> Workbench::source_property() const
    {
        if (designing || !inspecting || !active || inspected != active || !grid_node || !selected_field)
        {
            return {};
        }
        const auto &doc = *index.files[*active].session.document();
        const auto &row = fields.rows[visible[*selected_field]];
        if (doc.revision() != inspected_revision || row.kind != Kind::Property || row.node != *grid_node)
        {
            return {};
        }
        auto items = common_properties(doc, {&row.node, 1});
        auto it    = std::ranges::find(items, row.title, &SelectionProperty::name);
        if (it == items.end())
        {
            return {};
        }
        it->group = property_group(row.title);
        return std::move(*it);
    }

    void Workbench::update_property_view()
    {
        auto highlight = StylePatch {.foreground   = colors.info_text,
                                     .background   = colors.info_surface,
                                     .border       = colors.focus,
                                     .border_width = 1};
        take(group_fields->set_style(grouped ? highlight : StylePatch {}));
        take(sort_fields->set_style(grouped ? StylePatch {} : highlight));
        take(filter_fields->set_style(filtering ? highlight : StylePatch {}));
        std::function<str(const str &)> category;
        if (grouped)
        {
            category = property_group;
        }
        properties->set_table_view(std::move(category), filtering);
    }

    void Workbench::sync_panels()
    {
        const auto layout = take(workspace->snapshot());
        auto       shown  = [&](const str &key, Button &button)
        {
            const bool visible = !layout.hidden.contains(key);
            take(button.set_style(!canvas_only && visible && dock->item(key)->visible()
                                      ? StylePatch {.foreground = colors.info_text, .background = colors.info_surface}
                                      : StylePatch {}));
            return visible;
        };
        design_tools.docked = design_tools.destination && !layout.hidden.contains("design-tools");
        test_results.docked = test_results.destination && !layout.hidden.contains("test-results");
        browsing            = shown("project", *explorer);
        outlining           = shown("outline", *symbols_button);
        const bool previous = inspecting;
        inspecting          = shown("properties", *inspect_button);
        if (inspecting && !previous)
        {
            inspected.reset();
        }
        if (!inspecting)
        {
            value.reset();
        }
    }

    void Workbench::toggle_panel(const str &key)
    {
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (canvas_only)
        {
            select_view(true, false);
            if (dock->item(key)->visible())
            {
                return;
            }
        }
        const bool open_panel = key == "project" ? browsing : key == "outline" ? outlining : inspecting;
        const bool hide       = open_panel && dock->item(key)->visible();
        if (key == "properties" && !hide && !active)
        {
            note("请先打开文档");
            return;
        }
        if (!open_panel || hide)
        {
            auto result = hide ? workspace->hide("main", {key}) : workspace->show(key);
            if (!result)
            {
                note(result.error().message);
                return;
            }
        }
        if (hide)
        {
            if (active && tabs.at(*active).editor->visible())
            {
                window.focus(tabs.at(*active).editor->id());
            }
            else if (browsing)
            {
                window.focus(files->id());
            }
            note("项目与组件");
            return;
        }
        take(dock->select(key));
        if (key == "properties" && !open_panel)
        {
            sync_properties(true);
        }
        window.focus(key == "project"   ? files->id()
                     : key == "outline" ? outline->id()
                     : designing        ? search_attribute->id()
                                        : field_selector->id());
    }

    void Workbench::sync_properties(bool rebuild)
    {
        if (designing || !active || window.has_text_composition())
        {
            return;
        }
        const auto &doc       = *index.files[*active].session.document();
        const auto  selection = tabs.at(*active).editor->buffer().selection();
        bool        refresh   = rebuild || inspected != active || inspected_revision != doc.revision();
        if (!refresh && selection == last_selection)
        {
            if (grid_node)
            {
                auto path = properties->focused_path();
                if (!path.empty() && (!selected_field || fields.rows[visible[*selected_field]].title != path))
                {
                    auto item = std::ranges::find_if(visible,
                                                     [&](auto id)
                                                     {
                                                         auto &field = fields.rows[id];
                                                         return field.kind == Kind::Property &&
                                                                field.node == *grid_node && field.title == path;
                                                     });
                    if (item != visible.end())
                    {
                        select_field(item - visible.begin(), false);
                    }
                }
            }
            return;
        }
        last_selection = selection;
        if (refresh)
        {
            inspected          = active;
            inspected_revision = doc.revision();
            fields             = inspect(index);
            visible.clear();
            grid_node.reset();
            selected_field.reset();
            selector_rows.clear();
            selector_page.reset();
            for (size_t i = 0; i < fields.rows.size(); ++i)
            {
                const auto &item = fields.rows[i];
                if (item.site.file != *active)
                {
                    continue;
                }
                if (item.kind != Kind::Property)
                {
                    selector_rows.push_back(visible.size());
                }
                visible.push_back(i);
            }
            show_field_page(0);
        }
        size_t              cursor = take(doc.raw_offset(std::min(selection.anchor, selection.caret)));
        const auto          source = doc.snapshot();
        const UiSourceNode *node   = nullptr;
        if (source)
        {
            for (const auto &candidate : source->nodes)
            {
                if (candidate.declaration.begin <= cursor && cursor < candidate.declaration.end)
                {
                    node = &candidate;
                }
            }
        }
        if (visible.empty() || (node && node->properties.empty()) || (!node && selection.anchor != selection.caret))
        {
            take(field_selector->set_selection({}));
            selected_field.reset();
            value.reset();
            uses.clear();
            populate(*references, {});
            take(detail->set_text(!index.files[*active].page() ? "请选择 GUI 文档查看控件属性"
                                  : doc.error()                ? "请先修复语法错误"
                                                               : "选择控件以查看属性"));
            take(count->set_text("项目引用"));
            take(field_help->set_text(""));
            properties->select_path({});
            take(binding_editor->set_visibility(Visibility::Collapsed));
            if (node && !node->dynamic && index.files[*active].session.path())
            {
                bind_source(node->id);
            }
            else
            {
                grid_node.reset();
                properties->clear_target();
            }
            return;
        }
        size_t best    = 1; // 每个控件标题之后至少有一个可选属性。
        bool   matched = false;
        for (size_t row = 0; row < visible.size(); ++row)
        {
            const auto &field = fields.rows[visible[row]];
            auto        r     = field.kind == Kind::Property ? field.declaration : field.site.range;
            if (node && field.node == node->id && field.kind == Kind::Property && !matched)
            {
                best    = row;
                matched = true;
            }
            if (field.kind != Kind::Control && r.begin <= cursor && cursor <= r.end)
            {
                best = row;
                if (field.kind != Kind::Property)
                {
                    break;
                }
                matched = true;
            }
        }
        if (!refresh && selected_field == best)
        {
            return;
        }
        select_field(best, rebuild && matched);
    }

    void Workbench::show_field_page(size_t row)
    {
        // ComboBox accepts 256 entries. Page links select the adjacent control or reference.
        constexpr size_t capacity = 256;
        const size_t     size     = selector_rows.size() <= capacity ? capacity : capacity - 2;
        const size_t     offset   = std::ranges::lower_bound(selector_rows, row) - selector_rows.begin();
        const size_t     begin    = offset / size * size;
        if (selector_page == begin)
        {
            return;
        }
        LookupSpec options;
        auto       add = [&](size_t index, str label)
        {
            auto key = std::to_string(selector_rows[index]);
            options.entries.push_back({key, key, std::move(label)});
        };
        if (begin)
        {
            add(begin - 1, "上一页");
        }
        const auto end = std::min(begin + size, selector_rows.size());
        for (size_t i = begin; i < end; ++i)
        {
            const auto &item = fields.rows[visible[selector_rows[i]]];
            add(i, item.kind == Kind::Control
                       ? (item.title == item.key ? item.title : item.title + "   ·   " + item.key)
                       : "    ↳ " + item.key);
        }
        if (end < selector_rows.size())
        {
            add(end, "下一页");
        }
        take(field_selector->set_options(std::move(options)));
        selector_page = begin;
    }

    void Workbench::bind_source(size_t node)
    {
        if (grid_node == node)
        {
            return;
        }
        auto        id   = *active;
        const auto &file = index.files[id];
        const auto &type = file.session.document()->snapshot()->nodes.at(node - 1).type_range;
        if (std::ranges::any_of(file.symbols,
                                [&](const auto &symbol)
                                {
                                    return symbol.range == type && symbol.target;
                                }))
        {
            properties->clear_target();
            grid_node.reset();
            take(field_help->set_text("组件实例请在拆分视图编辑输入和事件"));
            return;
        }
        auto source = NativeDesigner::make_source_inspector(
            index.files[id].session.document(), TypeDB::instance().snapshot(), node,
            [this, id]
            {
                if (active != id)
                {
                    return;
                }
                take(tabs.at(id).editor->synchronize_document());
                edited = true;
                window.invalidate_close_approval();
            },
            {}, true);
        if (!source)
        {
            properties->clear_target();
            grid_node.reset();
            note(source.error().message);
            return;
        }
        take(properties->set_source(*source));
        grid_node = node;
    }

    void Workbench::select_field(size_t row, bool highlight)
    {
        if (!active || inspected != active || row >= visible.size() || window.has_text_composition())
        {
            return;
        }
        const auto &field = fields.rows[visible[row]];
        auto       &doc   = *index.files[*active].session.document();
        if (doc.revision() != inspected_revision)
        {
            return;
        }
        selected_field = row;
        auto target    = row;
        if (field.kind == Kind::Property)
        {
            auto owner = std::ranges::find_if(visible,
                                              [&](auto i)
                                              {
                                                  const auto &item = fields.rows[i];
                                                  return item.kind == Kind::Control && item.node == field.node;
                                              });
            target     = owner - visible.begin();
        }
        show_field_page(target);
        auto key = std::to_string(target);
        take(field_selector->set_selection({
            {key, key}
        }));
        if (index.files[*active].session.path() && !doc.snapshot()->nodes.at(field.node - 1).dynamic)
        {
            bind_source(field.node);
        }
        else
        {
            properties->clear_target();
            grid_node.reset();
        }
        if (highlight)
        {
            auto  range  = field.site.range;
            auto *editor = tabs.at(*active).editor;
            take(editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
            last_selection = editor->buffer().selection();
        }
        uses.clear();
        std::vector<str> labels;
        for (size_t i = 0; i < fields.rows.size(); ++i)
        {
            const auto &other = fields.rows[i];
            if (other.kind != field.kind || other.key != field.key || other.message != field.message)
            {
                continue;
            }
            auto       &file = index.files[other.site.file];
            const auto &text = file.session.document()->text();
            auto        line = 1 + std::count(text.begin(), text.begin() + other.site.range.begin, '\n');
            labels.push_back(std::format("{}    {}  ·  {}", line, file.name,
                                         file.session.document()->snapshot()->nodes[other.node - 1].type));
            uses.push_back(i);
        }
        populate(*references, std::move(labels));
        reference_caption = std::format("{}    {} 处{}",
                                        field.kind == Kind::Control    ? "同类型控件"
                                        : field.kind == Kind::Property ? "同类型属性"
                                                                       : "项目引用",
                                        uses.size(), fields.incomplete ? "  ·  部分" : "");
        take(count->set_text(str(expanded_uses ? "▾  " : "▸  ") + reference_caption));
        auto found = lookup(index, field, root, preview_dark, preview_language, dark);
        value.reset();
        if (found)
        {
            value = std::move(*found);
        }
        const bool editable = value && value->writable && index.files[*active].session.path();
        const bool config   = field.kind == Kind::Resource || field.kind == Kind::Model;
        const bool expression =
            field.kind == Kind::Property &&
            !doc.read_literal(TypeDB::instance().snapshot(), doc.revision(), field.node, field.title);
        take(binding_editor->set_visibility((config || expression) && editable ? Visibility::Visible
                                                                               : Visibility::Collapsed));
        take(input->set_text(value ? value->text : ""));
        take(input->set_read_only(!editable));
        take(apply->set_visibility(config ? Visibility::Collapsed : Visibility::Visible));
        take(write->set_visibility(config ? Visibility::Visible : Visibility::Collapsed));
        take(apply->set_enabled(editable && !config));
        take(write->set_enabled(editable && config));
        auto hint = value ? value->location : found.error().message;
        take(detail->set_text(value && !value->caption.empty() ? value->caption : hint));
        properties->select_path(field.kind == Kind::Property ? field.title : str {});
        static const std::map<str, str> help {
            {"Background",   "控件背景色。点击色块调整颜色和透明度。"                  },
            {"Foreground",   "控件的前景色，用于文字和图标。"                          },
            {"Flex",         "控件在父容器主轴上分配剩余空间的权重。"                  },
            {"Gap",          "相邻子项之间的间距，单位为 dp。"                         },
            {"Padding",      "内容与控件边界之间的距离。展开可分别编辑左、上、右、下。"},
            {"Margin",       "控件边界外的留白。展开可分别编辑左、上、右、下。"        },
            {"Text",         "控件显示的文本。"                                        },
            {"FontSize",     "文字的字号，单位为 dp。"                                 },
            {"Width",        "控件的指定宽度，单位为 dp。"                             },
            {"Height",       "控件的指定高度，单位为 dp。"                             },
            {"CornerRadius", "控件边框的圆角半径，单位为 dp。"                         },
            {"BorderWidth",  "控件边框的宽度，单位为 dp。"                             }
        };
        auto description = help.find(field.title);
        take(field_help->set_text(field.kind == Kind::Resource && value && !editable ? value->text
                                  : config                      ? "修改并保存预览配置中的 JSON 值。"
                                  : expression                  ? "此值由表达式提供。转到源码可查看绑定。"
                                  : field.kind == Kind::Control ? "选择属性查看说明，或展开下方引用。"
                                  : description != help.end()   ? description->second
                                                                : hint));
        note(hint + (editable ? (config ? "    JSON 标量，保存到配置" : "    应用后按 Ctrl+S 保存") : "    只读"));
    }

    void Workbench::follow_use()
    {
        auto row = references->selected_index();
        if (!active || !row || *row >= uses.size() || inspected != active || edited)
        {
            return;
        }
        auto prop = selected_field;
        if (!prop)
        {
            return;
        }
        auto  target = fields.rows[uses[*row]].site;
        auto  from   = fields.rows[visible[*prop]].site;
        auto *editor = tabs.at(*active).editor;
        if (target != from)
        {
            history.push_back({from, inspected_revision, editor->buffer().selection(), editor->text_scroll()});
        }
        open(target.file, target.range, true);
    }

    void Workbench::apply_field()
    {
        auto row = selected_field;
        if (!active || !row || !value || !value->writable || inspected != active)
        {
            return;
        }
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (!index.files[*active].session.path())
        {
            note("请先保存提取的组件");
            return;
        }
        const auto &field = fields.rows[visible[*row]];
        auto       &doc   = *index.files[*active].session.document();
        if (inspected_revision != doc.revision())
        {
            note("源码已变化，请重新选择");
            return;
        }
        str text(input->buffer().text());
        if (text == value->text)
        {
            note("值没有变化");
            return;
        }
        if (value->profile)
        {
            auto result = save_value(*value, root, text);
            if (!result)
            {
                note(result.error().message);
                return;
            }
            select_field(*row, false);
            if (preview)
            {
                preview->stale = true;
                preview_note("配置有变化，请重新预览");
            }
            note("已保存配置    " + field.key + "    F7 预览 A    F10 预览 B");
            return;
        }
        auto result = edit_property(doc, inspected_revision, field, std::move(text));
        if (!result)
        {
            note(result.error().message);
            return;
        }
        auto *editor = tabs.at(*active).editor;
        take(editor->synchronize_document());
        auto        current = doc.snapshot();
        const auto &node    = current->nodes.at(field.node - 1);
        auto        name    = field.key.substr(node.type.size() + 1);
        auto        range   = std::ranges::find(node.properties, name, &UiSourceProperty::name)->value;
        take(editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
        edited = true;
        window.invalidate_close_approval();
        window.focus(editor->id());
    }
} // namespace StudioProject
