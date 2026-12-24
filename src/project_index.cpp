#include "project.hpp"
#include "source.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <map>
#include <set>

namespace StudioProject
{
    namespace fs = std::filesystem;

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
            index.files.push_back({path.get_relative_path(Path {root.native()}), std::move(*document)});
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

    void Index::rebuild()
    {
        components = 0;
        problems.clear();
        imports_changed = false;
        std::map<str, std::vector<Position>> definitions;
        for (size_t id = 0; id < files.size(); ++id)
        {
            auto &file = files[id];
            file.symbols.clear();
            auto source = file.session.document()->snapshot();
            if (!source)
            {
                continue;
            }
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
                definitions[component.name].push_back({id, component.name_range});
                ++components;
            }
        }
        const auto types = TypeDB::instance().snapshot();
        for (size_t id = 0; id < files.size(); ++id)
        {
            const auto source = files[id].session.document()->snapshot();
            if (!source)
            {
                continue;
            }
            auto &symbols = files[id].symbols;
            for (const auto &component : source->components)
            {
                Symbol symbol {"组件  " + component.name, component.name_range};
                if (definitions.at(component.name).size() > 1)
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
                if (auto it = definitions.find(node.type); it != definitions.end())
                {
                    if (imports_changed)
                    {
                        symbol.problem = "导入已更改，保存后按 F5 重新读取";
                    }
                    else if (it->second.size() == 1)
                    {
                        symbol.target = it->second.front();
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
