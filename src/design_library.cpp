#include "design_library.hpp"
#include "profile.hpp"
#include "selection_properties.hpp"
#include <algorithm>

namespace StudioProject
{
    std::vector<LibraryEntry> design_library(const Index &index)
    {
        std::vector<LibraryEntry> result;
        for (size_t id = 0; id < index.files.size(); ++id)
        {
            const auto &file   = index.files[id];
            const auto  source = file.page() && file.present() ? file.session.document()->snapshot() : nullptr;
            if (!source)
            {
                continue;
            }
            for (const auto &component : source->components)
            {
                LibraryEntry entry;
                entry.name        = component.name;
                entry.file        = file.name;
                entry.component   = true;
                entry.declaration = {id, component.name_range};
                entry.revision    = file.session.document()->revision();
                entry.detail      = "共享定义 · " + file.name + "\n参数：";
                for (const auto &input : component.inputs)
                {
                    entry.detail += "\n  " + input.name + " = ";
                    if (input.fallback)
                    {
                        entry.detail +=
                            source->text.substr(input.fallback->begin, input.fallback->end - input.fallback->begin);
                    }
                    else
                    {
                        entry.required.push_back(input.name);
                        entry.detail += "必填（插入前填写表达式）";
                    }
                }
                if (component.inputs.empty())
                {
                    entry.detail += "无";
                }
                entry.detail += "\n插槽：";
                for (const auto &slot : component.slots)
                {
                    entry.slots.push_back(slot.name);
                    entry.detail += "\n  " + slot.name + (slot.required ? " · 必填" : " · 可选");
                }
                if (component.slots.empty())
                {
                    entry.detail += "无";
                }
                entry.detail += "\n事件：";
                for (const auto &event : component.emissions)
                {
                    entry.detail += "\n  " + event.name + " / " + std::to_string(event.arity) + " 参数";
                }
                if (component.emissions.empty())
                {
                    entry.detail += "无";
                }
                for (size_t owner = 0; owner < index.files.size(); ++owner)
                {
                    for (const auto &symbol : index.files[owner].symbols)
                    {
                        if (symbol.target == entry.declaration)
                        {
                            entry.references.push_back({owner, symbol.range});
                        }
                    }
                }
                std::set<size_t> affected {id};
                bool             changed = true;
                while (changed)
                {
                    changed = false;
                    for (size_t owner = 0; owner < index.files.size(); ++owner)
                    {
                        for (const auto &[_, edge] : index.files[owner].imports)
                        {
                            if (edge.target && affected.contains(edge.target->file))
                            {
                                changed = affected.insert(owner).second || changed;
                            }
                        }
                    }
                }
                for (auto owner : affected)
                {
                    if (owner != id)
                    {
                        entry.affected.push_back(index.files[owner].name);
                    }
                }
                entry.detail += "\n实例覆盖只改变调用方；修改共享定义将影响以下导入页面/模板：";
                for (const auto &name : entry.affected)
                {
                    entry.detail += "\n  " + name;
                }
                if (entry.affected.empty())
                {
                    entry.detail += "无";
                }
                result.push_back(std::move(entry));
            }
            for (const auto &style : source->styles)
            {
                LibraryEntry entry;
                entry.name        = style.name;
                entry.file        = file.name;
                entry.scope       = style.component;
                entry.declaration = {id, style.name_range};
                entry.revision    = file.session.document()->revision();
                entry.detail      = "共享样式 · " + file.name + " · " +
                                    (style.component.empty() ? "文件作用域" : style.component) + "\n";
                entry.detail += source->text.substr(style.body.begin, style.body.end - style.body.begin);
                for (const auto &node : source->nodes)
                {
                    for (const auto &property : node.properties)
                    {
                        if (property.name == "Style" || property.name == "Hovered" || property.name == "Pressed" ||
                            property.name == "Focused" || property.name == "Disabled" || property.name == "Selected" ||
                            property.name == "Error")
                        {
                            auto value = nlohmann::json::parse(
                                source->text.substr(property.value.begin, property.value.end - property.value.begin),
                                nullptr, false);
                            if (value.is_string() && value.get<str>() == style.name &&
                                resolve_style(*source, node, style.name) == &style)
                            {
                                entry.references.push_back({id, property.value});
                            }
                        }
                    }
                }
                entry.detail +=
                    "\n" + std::to_string(entry.references.size()) + " 个本文件字面量引用；动态或导入引用不推断。";
                result.push_back(std::move(entry));
            }
        }
        return result;
    }

    Result<size_t> insert_library_component(UiSourceBuffer &document, const TypeRegistrySnapshot &types, size_t parent,
                                            const str &owner, const LibraryEntry &entry,
                                            std::span<const std::pair<str, str>> inputs)
    {
        if (!entry.component)
        {
            return StudioProfile::invalid("请选择组件定义");
        }
        auto source = document.snapshot();
        if (!source || parent == 0 || parent > source->nodes.size())
        {
            return StudioProfile::invalid("插入位置已变化");
        }
        const auto selected = source->nodes[parent - 1];
        if (owner != entry.file)
        {
            const auto relative = project_path(
                std::filesystem::u8path(entry.file).lexically_relative(std::filesystem::u8path(owner).parent_path()));
            if (std::ranges::none_of(source->imports,
                                     [&](const auto &import)
                                     {
                                         return import.path == relative;
                                     }))
            {
                const auto          text = "import " + nlohmann::json(relative).dump() + ";\n";
                UiSourceReplacement edit {
                    {0, 0},
                    "",
                    text
                };
                auto status = document.apply(document.revision(), {&edit, 1});
                if (!status)
                {
                    return std::unexpected(status.error());
                }
            }
        }
        return document.insert_component(types, document.revision(), selected.id, entry.name, inputs, true);
    }

    DesignLibrary::~DesignLibrary()
    {
        if (scope)
        {
            scope->request_stop();
        }
    }
} // namespace StudioProject
