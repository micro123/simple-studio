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

    std::vector<SelectionProperty> common_properties(const UiSourceSnapshot &src, std::span<const size_t> nodes)
    {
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
