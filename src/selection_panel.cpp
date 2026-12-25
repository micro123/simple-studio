#include "workbench.hpp"
#include <libsimple/reflection/refl/constant.hpp>
#include <algorithm>
#include <cmath>
#include <format>

namespace StudioProject
{
    using namespace StudioUi;

    void Workbench::refresh_attributes()
    {
        const auto src = index.files[*active].session.document()->snapshot();
        attributes     = common_properties(*src, selected);
        filter_attributes();
    }

    void Workbench::filter_attributes()
    {
        auto             query = search_attribute->buffer().text();
        const str        group = category->selection().empty() ? "全部" : category->selection().front().key;
        std::vector<str> labels;
        filtered.clear();
        size_t best = 0;
        for (size_t i = 0; i < attributes.size(); ++i)
        {
            const auto &field = attributes[i];
            if (!field.matches(group, query))
            {
                continue;
            }
            if (field.name == attribute_name)
            {
                best = filtered.size();
            }
            filtered.push_back(i);
            labels.push_back(field.name);
        }
        populate(*attribute_list, std::move(labels));
        if (!filtered.empty())
        {
            take(attribute_list->set_selected_key(std::to_string(best)));
            take(attribute_list->reveal(best));
        }
        str title = "未选中控件";
        if (!selected.empty() && active)
        {
            auto  src  = index.files[*active].session.document()->snapshot();
            auto &node = src->nodes.at(selected.front() - 1);
            title      = selected.size() > 1 ? std::format("{} 个控件 · 公共属性", selected.size())
                         : node.name.empty() ? node.type
                                             : node.name;
        }
        take(selection_label->set_text(title));
        show_attribute();
    }

    void Workbench::show_attribute()
    {
        auto row = attribute_list->selected_index();
        theme_edit.reset();
        origin.reset();
        attribute_color->close_palette();
        attribute_color->cancel_edit();
        take(attribute_color->set_visibility(Visibility::Collapsed));
        take(trace_attribute->set_enabled(false));
        report = true;
        if (!row)
        {
            take(attribute_label->set_text(attributes.empty() ? "无可编辑的公共属性" : "没有匹配的属性"));
            take(attribute_status->set_text(""));
            take(choices->set_visibility(Visibility::Collapsed));
            take(attribute_input->set_visibility(Visibility::Visible));
            take(attribute_input->set_text(""));
            take(attribute_input->set_read_only(true));
            take(apply_attribute->set_enabled(false));
            take(reset_attribute->set_enabled(false));
            return;
        }
        const auto &field   = attributes[filtered[*row]];
        attribute_name      = field.name;
        const bool editable = !field.locked && index.files[*active].session.path();
        take(apply_attribute->set_enabled(editable));
        take(reset_attribute->set_enabled(editable && field.local));
        take(attribute_input->set_read_only(!editable));
        take(attribute_input->set_text(field.locked ? "" : field.literal));
        LookupSpec options;
        auto       add_option = [&](str literal, str label)
        {
            options.entries.push_back({literal, literal, label});
        };
        bool fixed = false;
        str  kind  = field.group;
        auto id    = field.type ? field.type->id() : null_type_id();
        if (id == get_type_id<bool>())
        {
            fixed = true;
            add_option("true", "true");
            add_option("false", "false");
        }
        else if (field.type && field.type->is_enum())
        {
            for (auto &constant : field.type->constants())
            {
                str name = constant->name().c_str();
                add_option("\"" + name + "\"", name);
            }
            if (options.entries.size() > 256)
            {
                options.entries.clear();
            }
            fixed = !options.entries.empty();
        }
        else if (id == get_type_id<Color>())
        {
            kind      = "颜色";
            auto text = field.literal;
            if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
            {
                text = text.substr(1, text.size() - 2);
            }
            if (editable && attribute_color->set_value(text))
            {
                take(attribute_color->set_visibility(Visibility::Visible));
            }
        }
        else if (id == get_type_id<Thickness>())
        {
            kind = "左 上 右 下";
            for (str v : {"0", "4", "8", "12", "16", "8 4", "12 6", "16 8"})
            {
                add_option("\"" + v + "\"", v);
            }
        }
        else if (field.name == "FontFamily")
        {
            kind = "字体族";
            for (str v : {"sans-serif", "serif", "monospace", "Noto Sans CJK SC"})
            {
                add_option("\"" + v + "\"", v);
            }
        }
        else if (field.name == "FontWeight")
        {
            for (str v : {"300", "400", "500", "600", "700", "800", "900"})
            {
                add_option(v, v);
            }
        }
        else if (id == get_type_id<float>() || field.name == "Width" || field.name == "Height" ||
                 field.name == "MaxWidth" || field.name == "MaxHeight" || id == get_type_id<int>())
        {
            kind = "数值";
            for (str v : {"0", "1", "2", "4", "8", "12", "14", "16", "20", "24", "32", "48", "64"})
            {
                add_option(v, v);
            }
        }
        if (field.locked)
        {
            kind = "只读";
        }
        else if (field.mixed)
        {
            kind = "混合值";
        }
        take(attribute_label->set_text(field.name + "   ·   " + kind));
        const bool show = editable && !options.entries.empty();
        take(choices->set_visibility(show ? Visibility::Visible : Visibility::Collapsed));
        take(attribute_input->set_visibility((show && fixed) || attribute_color->visible() ? Visibility::Collapsed
                                                                                           : Visibility::Visible));
        auto edit_layout        = attribute_input->layout();
        edit_layout.column_span = show ? 1 : 2;
        take(attribute_input->set_layout(edit_layout));
        auto choice_layout        = choices->layout();
        choice_layout.column      = fixed ? 0 : 1;
        choice_layout.column_span = fixed ? 2 : 1;
        take(choices->set_layout(choice_layout));
        if (show)
        {
            auto match = std::ranges::find(options.entries, field.literal, &LookupEntry::stable_key);
            bool known = match != options.entries.end();
            if (!fixed)
            {
                options.entries.insert(options.entries.begin(), LookupEntry {"preset", str("preset"), "预设", false});
            }
            take(choices->set_selection({}));
            take(choices->set_options(std::move(options)));
            if (!fixed)
            {
                take(choices->set_selection({
                    {"preset", str("preset")}
                }));
            }
            else if (known)
            {
                take(choices->set_selection({
                    {field.literal, field.literal}
                }));
            }
        }
        show_origin(field);
    }

    void Workbench::show_origin(const SelectionProperty &field)
    {
        const auto src  = index.files[*active].session.document()->snapshot();
        str        info = field.locked ? "表达式或重复声明" : field.local ? "本地声明" : "未声明";
        if (selected.size() > 1)
        {
            take(attribute_status->set_text(std::format("{} / {} 个本地声明", field.local, selected.size())));
            return;
        }
        const auto &node  = src->nodes.at(design_node - 1);
        const auto  local = std::ranges::find(node.properties, field.name, &UiSourceProperty::name);
        if (local != node.properties.end() &&
            std::ranges::count(node.properties, field.name, &UiSourceProperty::name) == 1)
        {
            origin = Position {*active, local->value};
        }

        static constexpr std::array<std::string_view, style_property_count> names {
            "Foreground",  "Background", "BorderColor", "Accent",     "FontSize",
            "BorderWidth", "Cursor",     "FontFamily",  "FontWeight", "FontStyle"};
        const auto property = std::ranges::find(names, std::string_view(field.name));
        if (canvas_ready && mounted.contains(design_node))
        {
            const auto  id   = mounted.at(design_node);
            const auto &view = *std::ranges::find(design_tree.nodes, id, &DiagnosticNode::id);
            for (const auto &binding : view.bindings)
            {
                if (binding.property == field.name)
                {
                    info = "绑定";
                }
            }
            if (property != names.end() && std::ranges::count(hit_nodes, design_node,
                                                              [](auto &p)
                                                              {
                                                                  return p.second;
                                                              }) == 1)
            {
                const auto                  slot   = size_t(property - names.begin());
                auto                       &winner = view.style_origins[slot];
                static constexpr std::array layers {"主题", "继承",     "默认",     "自动样式", "命名样式", "本地",
                                                    "条件", "默认交互", "自动交互", "交互",     "诊断"};
                str                         chain;
                for (auto &part : view.style_contributions)
                {
                    if (size_t(part.property) != slot)
                    {
                        continue;
                    }
                    if (!chain.empty())
                    {
                        chain += " → ";
                    }
                    chain += layers.at(size_t(part.origin.layer));
                    if (part.winner)
                    {
                        if (auto color = std::get_if<Color>(&part.value))
                        {
                            if (!field.local && attribute_color->visible())
                            {
                                take(attribute_color->set_color(*color));
                            }
                            chain += " #";
                            for (float c : *color)
                            {
                                chain += std::format("{:02x}", std::lround(c * 255));
                            }
                        }
                        else if (auto number = std::get_if<float>(&part.value))
                        {
                            chain += std::format(" {}", *number);
                        }
                        else if (auto weight = std::get_if<int>(&part.value))
                        {
                            chain += std::format(" {}", *weight);
                        }
                        else if (auto family = std::get_if<str>(&part.value))
                        {
                            chain += " " + *family;
                        }
                    }
                }
                if (!chain.empty())
                {
                    info = info == "绑定" ? "绑定 · " + chain : chain;
                }
                const auto &loc = winner.source;
                if (winner.layer != StyleLayer::Local && loc.line && loc.column)
                {
                    for (size_t i = 0; i < index.files.size(); ++i)
                    {
                        auto &file = index.files[i];
                        if (projection->path(file).to_string() != loc.file)
                        {
                            continue;
                        }
                        auto  &text  = file.session.document()->text();
                        size_t start = 0;
                        for (u32 n = 1; n < loc.line && start != str::npos; ++n)
                        {
                            start = text.find('\n', start);
                            if (start != str::npos)
                            {
                                ++start;
                            }
                        }
                        if (start == str::npos)
                        {
                            break;
                        }
                        auto begin = start + loc.column - 1;
                        if (begin >= text.size() || text.compare(begin, field.name.size(), field.name) != 0)
                        {
                            break;
                        }
                        origin = Position {
                            i,
                            {begin, begin + field.name.size()}
                        };
                        auto count =
                            std::ranges::count_if(design_tree.nodes,
                                                  [&](auto &other)
                                                  {
                                                      const auto &where = other.style_origins[slot].source;
                                                      return other.origin.source_identity && where.line == loc.line &&
                                                             where.column == loc.column && where.file == loc.file;
                                                  });
                        info = std::format("{} 处 · {}", count, info);
                        break;
                    }
                }
            }
        }
        if (canvas_ready && mounted.contains(design_node))
        {
            auto live = window.inspect(
                {.max_nodes = 4096, .max_depth = 128, .max_bytes = 4 * 1024 * 1024, .root = canvas->id()});
            if (live)
            {
                for (const auto &part : live->nodes)
                {
                    if (part.id == mounted.at(design_node))
                    {
                        for (const auto &binding : part.bindings)
                        {
                            if (binding.property == field.name)
                            {
                                info += std::format(" · 求值 {} 次", binding.state.evaluations);
                                if (binding.last_error)
                                {
                                    info += " · 绑定错误 " + std::to_string(int(*binding.last_error));
                                }
                                if (binding.edit_blocked)
                                {
                                    info += " · 保留草稿";
                                }
                            }
                        }
                    }
                }
            }
        }
        take(attribute_status->set_text(info));
        take(trace_attribute->set_enabled(origin.has_value()));
    }

    void Workbench::follow_origin()
    {
        if (!current_design() || !origin)
        {
            return;
        }
        auto target = *origin;
        toggle_design();
        open(target.file, target.range, true);
    }

    void Workbench::write_attribute(bool reset)
    {
        auto row = attribute_list->selected_index();
        if (!current_design() || !row || !index.files[*active].session.path())
        {
            return;
        }
        if (theme_edit)
        {
            if (reset)
            {
                show_attribute();
                return;
            }
            str value = attribute_input->buffer().text();
            if (attribute_color->visible())
            {
                if (!attribute_color->commit_edit() || attribute_color->value().empty())
                {
                    note("颜色无效");
                    return;
                }
                value = "\"" + attribute_color->value() + "\"";
            }
            auto result = save_value(*theme_edit, root, std::move(value));
            if (!result)
            {
                note(result.error().message);
                return;
            }
            note("已保存共享资源    " + theme_edit->caption + "    " + str(attribute_status->text()));
            theme_edit.reset();
            design_file.reset();
            if (preview)
            {
                preview->stale = true;
            }
            return;
        }
        const auto &field = attributes[filtered[*row]];
        if (field.locked)
        {
            return;
        }
        std::optional<str> literal;
        if (!reset)
        {
            if (attribute_color->visible())
            {
                if (!attribute_color->commit_edit() || attribute_color->value().empty())
                {
                    note("请输入十六进制颜色或从色板选择");
                    return;
                }
                literal = "\"" + attribute_color->value() + "\"";
            }
            else
            {
                literal = attribute_input->visible()     ? str(attribute_input->buffer().text())
                          : choices->selection().empty() ? str {}
                                                         : choices->selection().front().key;
            }
            if (literal->empty())
            {
                note("请输入或选择属性值");
                return;
            }
            if (!field.mixed && *literal == field.literal)
            {
                note("值没有变化");
                return;
            }
        }
        auto doc    = take(projection->candidate(index.files[*active]));
        auto status = change_literals(*doc, doc->revision(), selected, field.name, literal);
        if (!status)
        {
            note("属性值无效    " + status.error().message);
            return;
        }
        commit_design(doc->text(), design_node);
        if (edited)
        {
            keep_selection = selected;
        }
        note(std::format("{} {} · {} 个控件", reset ? "已重置" : "已应用", field.name, selected.size()));
    }
} // namespace StudioProject
