#include "project.hpp"
#include "source.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/native_gui/ui_source_query.hpp>
#include <map>
#include <ranges>
#include <set>

namespace StudioProject
{
    namespace fs = std::filesystem;

    std::optional<Position> template_origin(const Index &index, const DiagnosticOrigin &origin, bool repeated)
    {
        if (origin.source_digest.empty())
        {
            return {};
        }
        const auto file = std::ranges::find(index.files, origin.source.file, &File::name);
        if (file == index.files.end() || !file->page())
        {
            return {};
        }
        auto source = file->session.document()->snapshot();
        if (!source || source->digest != origin.source_digest)
        {
            return {};
        }
        const auto node = std::ranges::find_if(source->nodes,
                                               [&](const auto &part)
                                               {
                                                   return (part.dynamic || repeated) &&
                                                          part.declaration.begin == origin.source_begin &&
                                                          part.declaration.end == origin.source_end;
                                               });
        if (node == source->nodes.end())
        {
            return {};
        }
        return Position {size_t(file - index.files.begin()), node->declaration};
    }

    Result<Index> read(const fs::path &root, const fs::path &entry)
    {
        if (entry.has_root_path())
        {
            return StudioSource::refused("请使用相对于项目目录的入口路径");
        }
        Index                      index;
        std::map<fs::path, size_t> loaded;
        std::set<fs::path>         active;
        size_t                     bytes = 0;
        // Each failed edge belongs to the importing file. Keep unrelated branches navigable.
        auto                       visit = [&](auto &&self, const Path &path) -> Result<size_t>
        {
            auto file = StudioSource::resolve(root, path);
            if (!file)
            {
                return std::unexpected(file.error());
            }
            if (active.contains(*file))
            {
                return StudioSource::refused("循环导入");
            }
            if (auto it = loaded.find(*file); it != loaded.end())
            {
                return it->second;
            }
            if (active.size() > 32 || loaded.size() >= 65)
            {
                return StudioSource::refused("导入层数或文件数达到上限");
            }
            auto document = NativeDesigner::SourceFile::open(path);
            if (!document)
            {
                return std::unexpected(document.error());
            }
            auto source = document->document()->snapshot();
            if (!source)
            {
                return std::unexpected(*document->document()->error());
            }
            if (bytes + source->text.size() > 8 * UiSourceBuffer::maximum_bytes)
            {
                return StudioSource::refused("项目源码超过 8 MiB");
            }
            bytes += source->text.size();
            const auto id = index.files.size();
            loaded.emplace(*file, id);
            active.insert(*file);
            index.files.push_back({project_path(file->lexically_relative(root)), std::move(*document)});
            for (const auto &item : source->imports)
            {
                Symbol symbol {"导入  " + item.path, item.literal};
                auto   child = self(self, path.parent() / item.path);
                if (child)
                {
                    symbol.target = Position {*child, {}};
                }
                else
                {
                    symbol.problem = child.error().message;
                    if (auto location = ui_error_location(child.error()))
                    {
                        symbol.problem =
                            std::format("第 {} 行第 {} 列    {}", location->line, location->column, symbol.problem);
                    }
                }
                index.files[id].imports.emplace(item.path, std::move(symbol));
            }
            active.erase(*file);
            return id;
        };
        auto first = visit(visit, Path {(root / entry).native()});
        if (!first)
        {
            return std::unexpected(first.error());
        }

        index.rebuild();
        return index;
    }

    Completion complete(const Index &index, size_t file, TextSelection selection)
    {
        const auto &doc   = *index.files[file].session.document();
        auto [start, end] = std::minmax(selection.anchor, selection.caret);
        const auto at     = *doc.raw_offset(end);
        Completion result {
            doc.revision(),
            {start, end}
        };
        for (const auto &token : doc.tokens())
        {
            if (token.range.begin >= at)
            {
                break;
            }
            if (token.range.end < at)
            {
                continue;
            }
            if (token.kind == UiSourceTokenKind::Comment || token.kind == UiSourceTokenKind::String ||
                token.kind == UiSourceTokenKind::Incomplete)
            {
                return result;
            }
            if (token.kind == UiSourceTokenKind::Name && start == end)
            {
                result.range = {*doc.view_offset(token.range.begin), *doc.view_offset(token.range.end)};
            }
        }
        result.prefix = doc.view().substr(result.range.begin, end - result.range.begin);
        auto add      = [&](str name, str category)
        {
            if (name.starts_with(result.prefix) && name.size() <= 256)
            {
                result.candidates.emplace(std::move(name), std::move(category));
            }
        };
        auto types = TypeDB::instance().snapshot();
        if (auto source = doc.snapshot())
        {
            for (auto &node : source->nodes | std::views::reverse)
            {
                if (node.body.begin > at || node.body.end < at)
                {
                    continue;
                }
                if (auto info = describe_ui_control(types, node.type))
                {
                    for (auto &property : info->properties)
                    {
                        if (property.writable)
                        {
                            add(property.name,
                                node.type + " 属性    " +
                                    (property.value_type ? str(property.value_type->name()) : property.declaring_type));
                        }
                    }
                }
                else
                {
                    for (const auto &symbol : index.files[file].symbols)
                    {
                        if (symbol.range != node.type_range || !symbol.target)
                        {
                            continue;
                        }
                        auto part      = index.files[symbol.target->file].session.document()->snapshot();
                        auto component = std::ranges::find(part->components, node.type, &UiSourceComponent::name);
                        if (component != part->components.end())
                        {
                            for (const auto &input : component->inputs)
                            {
                                add(input.name, node.type + " 输入");
                            }
                            for (const auto &event : component->emissions)
                            {
                                add(event.name, node.type + " 事件");
                            }
                        }
                    }
                }
                break;
            }
        }
        for (const auto &part : index.files)
        {
            if (!part.page() || !part.present())
            {
                continue;
            }
            if (auto source = part.session.document()->snapshot())
            {
                for (const auto &component : source->components)
                {
                    add(component.name, "项目组件");
                }
            }
        }
        for (auto &name : index.project_controls)
        {
            add(name, "项目控件");
        }
        for (auto &name : ui_control_names(types))
        {
            add(name.substr(name.find_last_of(".:") + 1), "控件");
        }
        return result;
    }

    void Index::relink_imports()
    {
        for (auto &file : files)
        {
            if (!file.page() || !file.present())
            {
                continue;
            }
            auto snapshot = file.session.document()->snapshot();
            if (!snapshot)
            {
                continue;
            }
            file.imports.clear();
            for (const auto &item : snapshot->imports)
            {
                auto       relative = (fs::u8path(file.name).parent_path() / fs::u8path(item.path)).lexically_normal();
                const auto target_name = project_path(relative);
                const auto target      = std::ranges::find(files, target_name, &File::name);
                Symbol     symbol {"导入  " + item.path, item.literal};
                if (target != files.end() && target->present())
                {
                    symbol.target = Position {size_t(target - files.begin()), {}};
                }
                else
                {
                    symbol.problem = "导入目标不存在";
                }
                file.imports.emplace(item.path, std::move(symbol));
            }
        }
    }

    void Index::rebuild()
    {
        components = 0;
        problems.clear();
        imports_changed = false;
        std::vector<std::shared_ptr<const UiSourceSnapshot>> pages;
        std::vector<size_t>                                  ids;
        std::map<str, size_t>                                owners;
        std::map<str, size_t>                                definitions;
        for (size_t id = 0; id < files.size(); ++id)
        {
            auto &file = files[id];
            if (!file.page() || !file.present())
            {
                continue;
            }
            file.symbols.clear();
            auto source = file.session.document()->snapshot();
            if (!source)
            {
                continue;
            }
            owners.emplace(source->file, id);
            ids.push_back(id);
            pages.push_back(source);
            std::set<str> imported;
            for (const auto &item : source->imports)
            {
                imported.insert(item.path);
                auto   known = file.imports.find(item.path);
                Symbol symbol {"导入  " + item.path, item.literal};
                if (known == file.imports.end())
                {
                    imports_changed = true;
                    symbol.problem  = "新增导入，保存后按 F5 重新读取";
                }
                else
                {
                    symbol.target  = known->second.target;
                    symbol.problem = known->second.problem;
                }
                file.symbols.push_back(std::move(symbol));
            }
            imports_changed |= imported.size() != file.imports.size();
            for (const auto &component : source->components)
            {
                ++definitions[component.name];
                ++components;
            }
        }
        const auto scopes =
            query_ui_components(pages,
                                [&](const UiSourceSnapshot &source, const UiSourceImport &entry) -> str
                                {
                                    const auto &imports = files[owners.at(source.file)].imports;
                                    const auto  known   = imports.find(entry.path);
                                    if (known != imports.end() && known->second.target)
                                    {
                                        if (auto target =
                                                files[known->second.target->file].session.document()->snapshot())
                                        {
                                            return target->file;
                                        }
                                    }
                                    return {};
                                })
                .value();
        const auto types = TypeDB::instance().snapshot();
        for (size_t i = 0; i < pages.size(); ++i)
        {
            const auto  id      = ids[i];
            const auto &source  = pages[i];
            const auto &refs    = scopes[i].references;
            auto       &symbols = files[id].symbols;
            for (const auto &component : source->components)
            {
                Symbol symbol {"组件  " + component.name, component.name_range};
                if (definitions.at(component.name) > 1)
                {
                    symbol.problem = "同名组件，无法唯一定位";
                }
                symbols.push_back(std::move(symbol));
            }
            for (const auto &node : source->nodes)
            {
                if (node.type_range.begin == node.type_range.end)
                {
                    continue;
                }
                Symbol symbol {(node.dynamic ? "动态引用  " : "引用  ") + node.type, node.type_range};
                if (auto it = refs.find(node.id); it != refs.end())
                {
                    if (imports_changed)
                    {
                        symbol.problem = "导入已更改，保存后按 F5 重新读取";
                    }
                    else if (it->second.size() == 1)
                    {
                        const auto [page, component] = it->second.front();
                        symbol.target = Position {ids[page], pages[page]->components[component].name_range};
                    }
                    else
                    {
                        symbol.problem = "存在多个同名定义";
                    }
                }
                else
                {
                    auto [control, inserted] = controls.try_emplace(node.type);
                    if (inserted)
                    {
                        control->second = describe_ui_control(types, node.type).has_value();
                    }
                    if (control->second)
                    {
                        if (!node.dynamic)
                        {
                            const auto &doc = *files[id].session.document();
                            for (const auto &property : node.properties)
                            {
                                if (!property.literal)
                                {
                                    continue;
                                }
                                auto value = doc.read_literal(types, doc.revision(), node.id, property.name);
                                if (!value && value.error().kind != ErrorKind::NotFound &&
                                    value.error().kind != ErrorKind::ReadOnly)
                                {
                                    symbols.push_back({"属性  " + node.type + "." + property.name,
                                                       property.value,
                                                       {},
                                                       "属性值无效    " + value.error().message});
                                }
                            }
                        }
                        continue;
                    }
                    if (project_controls.contains(node.type))
                    {
                        symbol.title = "项目控件  " + node.type;
                    }
                    else
                    {
                        symbol.problem = "未找到静态定义，可能需要项目注册的控件";
                    }
                }
                symbols.push_back(std::move(symbol));
            }
            std::ranges::sort(symbols, {},
                              [](const Symbol &symbol)
                              {
                                  return symbol.range.begin;
                              });
            for (const auto &symbol : symbols)
            {
                if (!symbol.problem.empty())
                {
                    problems.push_back({id, symbol.range});
                }
            }
        }
    }
} // namespace StudioProject
