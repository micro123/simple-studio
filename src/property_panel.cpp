#include "workbench.hpp"

namespace StudioProject
{
    using namespace StudioUi;

    void Workbench::sync_panels()
    {
        const auto layout = take(workspace->snapshot());
        auto       shown  = [&](const str &key, Button &button)
        {
            const bool visible = !layout.hidden.contains(key);
            take(button.set_style(visible && dock->item(key)->visible()
                                      ? StylePatch {.foreground = colors.info_text, .background = colors.info_surface}
                                      : StylePatch {}));
            return visible;
        };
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
                                        : properties->id());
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
            return;
        }
        last_selection = selection;
        if (refresh)
        {
            inspected          = active;
            inspected_revision = doc.revision();
            fields             = inspect(index);
            visible.clear();
            std::vector<str> labels;
            for (size_t i = 0; i < fields.rows.size(); ++i)
            {
                if (fields.rows[i].site.file != *active)
                {
                    continue;
                }
                visible.push_back(i);
                labels.push_back(fields.rows[i].title);
            }
            populate(*properties, std::move(labels));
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
            take(properties->set_selected_key({}));
            value.reset();
            uses.clear();
            populate(*references, {});
            take(detail->set_text(doc.error()       ? "请先修复语法错误"
                                  : node            ? "当前控件无直接属性"
                                  : visible.empty() ? "当前文件无直接属性"
                                                    : "请在源码中编辑当前声明"));
            take(count->set_text("项目引用"));
            take(boolean->set_visibility(Visibility::Collapsed));
            take(input->set_visibility(Visibility::Visible));
            take(input->set_text(""));
            take(input->set_read_only(true));
            take(write->set_visibility(Visibility::Collapsed));
            take(apply->set_visibility(Visibility::Visible));
            take(apply->set_enabled(false));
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
        if (!refresh && properties->selected_index() == best)
        {
            return;
        }
        take(properties->set_selected_key(std::to_string(best)));
        if (refresh)
        {
            take(properties->scroll_to(best > 2 ? best - 2 : 0));
        }
        else
        {
            take(properties->reveal(best));
        }
        select_field(best, rebuild && matched);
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
        take(count->set_text(std::format("{}    {} 处{}",
                                         field.kind == Kind::Control    ? "同类型控件"
                                         : field.kind == Kind::Property ? "同类型属性"
                                                                        : "项目引用",
                                         uses.size(), fields.incomplete ? "  ·  部分" : "")));
        auto found = lookup(index, field, root);
        value.reset();
        if (found)
        {
            value = std::move(*found);
        }
        const bool editable = value && value->writable && index.files[*active].session.path();
        const bool config   = field.kind == Kind::Resource || field.kind == Kind::Model;
        bool       use_bool = false;
        if (field.kind == Kind::Property && editable)
        {
            auto scalar = doc.read_literal(TypeDB::instance().snapshot(), doc.revision(), field.node, field.title);
            if (scalar)
            {
                if (auto b = scalar->try_get<bool>())
                {
                    use_bool = true;
                    take(boolean->set_selection({
                        {*b ? "true" : "false", *b}
                    }));
                }
            }
        }
        take(input->set_visibility(use_bool ? Visibility::Collapsed : Visibility::Visible));
        take(boolean->set_visibility(use_bool ? Visibility::Visible : Visibility::Collapsed));
        take(input->set_text(value ? value->text : ""));
        take(input->set_read_only(!editable));
        take(apply->set_visibility(config ? Visibility::Collapsed : Visibility::Visible));
        take(write->set_visibility(config ? Visibility::Visible : Visibility::Collapsed));
        take(apply->set_enabled(editable && !config));
        take(write->set_enabled(editable && config));
        auto hint = value ? value->location : found.error().message;
        take(detail->set_text(value && !value->caption.empty() ? value->caption : hint));
        note(hint + (editable ? (config ? "    JSON 标量，保存到配置" : "    应用后按 Ctrl+S 保存") : "    只读"));
    }

    void Workbench::follow_use()
    {
        auto row = references->selected_index();
        if (!active || !row || *row >= uses.size() || inspected != active || edited)
        {
            return;
        }
        auto prop = properties->selected_index();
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
        auto row = properties->selected_index();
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
        str text = boolean->visible() ? boolean->selection().front().key : str(input->buffer().text());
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
