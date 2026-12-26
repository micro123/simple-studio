#include "selection_properties.hpp"
#include "source.hpp"
#include <algorithm>
#include <cctype>

namespace StudioProject
{
    bool SelectionProperty::matches(const str &category, std::string_view query) const
    {
        if (category != "全部" && (category == "本地" ? !local : group != category))
        {
            return false;
        }
        return query.empty() || !std::ranges::search(name, query,
                                                     [](unsigned char a, unsigned char b)
                                                     {
                                                         return std::tolower(a) == std::tolower(b);
                                                     })
                                     .empty();
    }

    std::vector<SelectionProperty> common_properties(const UiSourceBuffer &doc, std::span<const size_t> nodes)
    {
        const auto                    &src = *doc.snapshot();
        std::vector<SelectionProperty> result;
        const auto                     types = TypeDB::instance().snapshot();
        std::map<str, UiControlInfo>   controls;
        for (auto id : nodes)
        {
            const auto &node = src.nodes.at(id - 1);
            if (node.dynamic)
            {
                return {};
            }
            if (!controls.contains(node.type))
            {
                auto info = describe_ui_control(types, node.type);
                if (!info)
                {
                    return {};
                }
                controls.emplace(node.type, std::move(*info));
            }
        }
        if (controls.empty())
        {
            return {};
        }
        for (const auto &field : controls.begin()->second.properties)
        {
            if (!field.writable)
            {
                continue;
            }
            if (!std::ranges::all_of(controls,
                                     [&](const auto &entry)
                                     {
                                         const auto &list = entry.second.properties;
                                         auto        it   = std::ranges::find(list, field.name, &UiPropertyInfo::name);
                                         return it != list.end() && it->writable &&
                                                (it->identity == field.identity ||
                                                 (field.value_type && it->value_type == field.value_type));
                                     }))
            {
                continue;
            }
            SelectionProperty item;
            item.name  = field.name;
            item.type  = field.value_type;
            item.group = field.kind == UiPropertyKind::Styled     ? "样式"
                         : field.kind == UiPropertyKind::Attached ? "附加"
                         : (field.effects & (PropertyEffects::Arrange | PropertyEffects::Measure |
                                             PropertyEffects::ParentArrange | PropertyEffects::ParentMeasure)) !=
                                 PropertyEffects::None
                             ? "布局"
                             : "常规";
            for (auto id : nodes)
            {
                const auto &list = src.nodes[id - 1].properties;
                for (const auto &decl : list)
                {
                    if (decl.name != field.name)
                    {
                        continue;
                    }
                    auto text = src.text.substr(decl.value.begin, decl.value.end - decl.value.begin);
                    if (item.local++ && item.literal != text)
                    {
                        item.mixed = true;
                    }
                    if (!item.emphasized)
                    {
                        const auto &properties = controls.at(src.nodes[id - 1].type).properties;
                        const auto &property   = *std::ranges::find(properties, field.name, &UiPropertyInfo::name);
                        if (!property.default_value || !decl.literal)
                        {
                            item.emphasized = true;
                        }
                        else
                        {
                            auto value      = doc.read_literal(types, doc.revision(), id, field.name);
                            item.emphasized = !value || !(*value == *property.default_value);
                        }
                    }
                    item.literal = std::move(text);
                    item.locked |= !decl.literal || std::ranges::count(list, field.name, &UiSourceProperty::name) != 1;
                }
            }
            item.mixed |= item.local && item.local != nodes.size();
            if (item.mixed)
            {
                item.literal.clear();
            }
            result.push_back(std::move(item));
        }
        std::ranges::stable_sort(result,
                                 [](auto &a, auto &b)
                                 {
                                     return bool(a.local) > bool(b.local);
                                 });
        return result;
    }

    const UiSourceStyle *resolve_style(const UiSourceSnapshot &src, const UiSourceNode &node, const str &name)
    {
        const UiSourceStyle *file {};
        for (const auto &style : src.styles)
        {
            if (style.name == name)
            {
                if (style.component == node.component)
                {
                    return &style;
                }
                if (style.component.empty())
                {
                    file = &style;
                }
            }
        }
        return file;
    }

    bool is_state_style(const str &name)
    {
        return std::ranges::find(style_states, name, &StateOption::property) != std::end(style_states);
    }

    Status edit_style(UiSourceBuffer &doc, size_t id, StyleEdit action, const str &name, const str &property)
    {
        using StudioSource::refused;
        const auto  src  = doc.snapshot();
        const auto &node = src->nodes.at(id - 1);
        if (node.dynamic)
        {
            return refused("动态节点请在源码中编辑");
        }
        const auto &fields  = node.properties;
        const auto  current = std::ranges::find(fields, property, &UiSourceProperty::name);
        const bool  bound   = current != fields.end();
        if (bound && (!current->literal || std::ranges::count(fields, property, &UiSourceProperty::name) != 1))
        {
            return refused("存在多个样式或表达式，请在源码中处理");
        }
        const auto *rule = resolve_style(*src, node, name);
        const auto  text = [&](UiSourceRange r)
        {
            return src->text.substr(r.begin, r.end - r.begin);
        };
        std::vector<UiSourceReplacement> edits;
        auto                             replace = [&](UiSourceRange range, str value)
        {
            edits.push_back({range, text(range), std::move(value)});
        };
        const auto color = [](const auto &p)
        {
            return p.name == "Foreground" || p.name == "Background" || p.name == "BorderColor" || p.name == "Accent";
        };
        const auto reference = "\"" + name + "\"";
        if (action == StyleEdit::Detach)
        {
            if (!bound)
            {
                return refused("没有命名样式");
            }
            replace(current->declaration, {});
        }
        else if (action == StyleEdit::Apply)
        {
            if (!rule || rule->ambiguous)
            {
                return refused("未找到唯一的样式");
            }
            if (property != "Style" && !std::ranges::all_of(rule->properties, color))
            {
                return refused("交互样式只能包含前景、背景、边框色和强调色");
            }
            if (bound)
            {
                replace(current->value, reference);
            }
            else
            {
                replace({node.body.begin, node.body.begin}, " " + property + ": " + reference + ";");
            }
        }
        else
        {
            const bool extract = action == StyleEdit::Extract;
            if (extract)
            {
                if (bound || rule || name.empty())
                {
                    return refused("已有样式引用、名称为空或已被占用");
                }
            }
            else if (!rule || rule->ambiguous || !bound || text(current->value) != reference)
            {
                return refused("需要唯一的当前样式");
            }
            const bool interactive =
                !extract && std::ranges::any_of(src->nodes,
                                                [&](const UiSourceNode &item)
                                                {
                                                    return std::ranges::any_of(item.properties,
                                                                               [&](const auto &p)
                                                                               {
                                                                                   return is_state_style(p.name) &&
                                                                                          p.literal &&
                                                                                          text(p.value) == reference;
                                                                               }) &&
                                                           resolve_style(*src, item, name) == rule;
                                                });
            const auto nl = src->text.contains("\r\n") ? "\r\n" : "\n";
            str        body;
            for (const auto &p : fields)
            {
                if (!color(p) && p.name != "FontFamily" && p.name != "FontWeight" && p.name != "FontStyle" &&
                    p.name != "FontSize" && p.name != "BorderWidth")
                {
                    continue;
                }
                if (!p.literal || std::ranges::count(fields, p.name, &UiSourceProperty::name) != 1)
                {
                    return refused("样式含表达式或重复声明");
                }
                if (interactive && !color(p))
                {
                    return refused("该样式还用于交互状态，不能写入字体或边框宽度");
                }
                replace(p.declaration, extract && edits.empty() ? "Style: " + reference + ";" : str {});
                if (!extract)
                {
                    const auto &props = rule->properties;
                    auto        found = std::ranges::find(props, p.name, &UiSourceProperty::name);
                    if (found != props.end())
                    {
                        if (!found->literal || std::ranges::count(props, p.name, &UiSourceProperty::name) != 1)
                        {
                            return refused("共享样式含表达式或重复声明");
                        }
                        replace(found->value, text(p.value));
                        continue;
                    }
                }
                body += "    " + text(p.declaration) + nl;
            }
            if (edits.empty())
            {
                return refused("没有可提取的本地外观声明");
            }
            if (extract)
            {
                const auto component = std::ranges::find(src->components, node.component, &UiSourceComponent::name);
                const auto offset    = component->declaration.begin;
                replace({offset, offset}, "style " + name + " {" + nl + body + "}" + nl + nl);
            }
            else if (!body.empty())
            {
                replace({rule->body.end, rule->body.end}, str(nl) + body);
            }
        }
        auto candidate = UiSourceBuffer::create(src->text, src->file);
        if (!candidate)
        {
            return std::unexpected(candidate.error());
        }
        if (auto result = (*candidate)->apply((*candidate)->revision(), edits); !result)
        {
            return result;
        }
        const auto next = (*candidate)->snapshot();
        if (!next || (action == StyleEdit::Extract && !resolve_style(*next, node, name)))
        {
            return refused("请输入有效的样式名");
        }
        return replace_source(doc, doc.revision(), next->text);
    }

    Status change_literals(UiSourceBuffer &doc, u64 revision, std::span<const size_t> nodes, const str &name,
                           const std::optional<str> &literal)
    {
        auto src = doc.snapshot();
        if (!src || doc.revision() != revision || nodes.empty())
        {
            return StudioSource::refused("选区已变化，请重新选择");
        }
        auto types = TypeDB::instance().snapshot();
        if (literal)
        {
            std::vector<UiSourceLiteralEdit> changes;
            for (auto id : nodes)
            {
                changes.push_back({id, {{name, *literal}}});
            }
            return doc.set_node_literals(types, revision, changes);
        }
        auto copy = UiSourceBuffer::create(src->text, src->file);
        if (!copy)
        {
            return std::unexpected(copy.error());
        }
        for (auto id : nodes)
        {
            const auto &list = src->nodes.at(id - 1).properties;
            auto        it   = std::ranges::find(list, name, &UiSourceProperty::name);
            if (it == list.end())
            {
                continue;
            }
            if (!it->literal)
            {
                return StudioSource::refused("表达式需在源码中修改");
            }
            if (auto removed = (*copy)->remove_property(types, (*copy)->revision(), id, name); !removed)
            {
                return removed;
            }
        }
        if ((*copy)->text() == src->text)
        {
            return StudioSource::refused("没有本地声明");
        }
        return replace_source(doc, revision, (*copy)->text());
    }
} // namespace StudioProject
