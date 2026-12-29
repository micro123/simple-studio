#pragma once
#include "layout.hpp"
#include "project_path.hpp"
#include <libsimple/native_gui/source_file.hpp>
#include <libsimple/native_gui/ui_document.hpp>
#include <charconv>
#include <cmath>
#include <filesystem>

namespace StudioSource
{
    using namespace Simple;
    using namespace Simple::NativeGui;
    namespace fs = std::filesystem;

    inline auto refused(str message)
    {
        return std::unexpected(Error {ErrorKind::ReadOnly, "studio.source", 0, std::move(message)});
    }

    // An endpoint supplies hints, never the authority to choose the project or an overwrite path.
    inline Result<fs::path> resolve(const fs::path &project, const Path &file)
    {
        const auto utf8 = file.path();
        fs::path   absolute {std::u8string(utf8.begin(), utf8.end())};
        if (project.empty() || file.schema() != "file" || !absolute.is_absolute() || absolute.extension() != ".gui")
        {
            return refused("需要项目内 .gui 文件的绝对路径");
        }
        auto relative = absolute.lexically_relative(project);
        if (relative.empty() || *relative.begin() == ".." || absolute != absolute.lexically_normal())
        {
            return refused("文件不在指定项目内");
        }
        std::error_code ec;
        if (fs::canonical(absolute, ec) != absolute || ec || !fs::is_regular_file(absolute, ec))
        {
            return refused("文件不存在或路径经过符号链接");
        }
        return absolute;
    }

    inline Status verify(const InspectionTree &live, WindowId window, u64 scene, const InspectionNode &node)
    {
        const auto &decl = node.declaration;
        if (live.truncated || live.window != window || live.scene != scene)
        {
            return refused("窗口已变化或控件树不完整");
        }
        const auto *actual = StudioLayout::find(live, node.id);
        if (!actual || actual->declaration != decl || actual->source.file != node.source.file ||
            actual->source.line != node.source.line || actual->source.column != node.source.column ||
            actual->type != node.type || actual->name != node.name || actual->parent != node.parent ||
            !actual->layout || !node.layout || actual->layout->width != node.layout->width)
        {
            return refused("运行时实例或宽度已变化，请刷新");
        }
        if (!decl.identity || !decl.instance || !decl.generation || decl.digest.size() != 64 || decl.end <= decl.begin)
        {
            return refused("需要由本地文件载入并固定依赖的页面");
        }
        if (!decl.dependency_digest.empty())
        {
            if (decl.dependency_digest.size() != 64)
            {
                return refused("导入图版本不完整");
            }
            return {};
        }
        const auto count = std::ranges::count_if(live.nodes,
                                                 [&](const InspectionNode &n)
                                                 {
                                                     return n.source.file == node.source.file &&
                                                            n.declaration.begin == decl.begin &&
                                                            n.declaration.end == decl.end;
                                                 });
        if (count != 1)
        {
            return refused("同一声明对应多个实例");
        }
        return {};
    }

    struct Location
    {
        str                              instance, definition;
        str                              file;
        std::vector<std::pair<str, str>> versions;
        UiSourceRange                    type;
    };

    inline Result<Location> locate_import(const fs::path &project, const InspectionTree &tree,
                                          const InspectionNode &node, const fs::path &project_entry = {})
    {
        const auto           &d     = node.declaration;
        const InspectionNode *entry = &node, *instance = nullptr;
        for (auto *p = &node; p && p->declaration.dependency_digest == d.dependency_digest;
             p       = StudioLayout::find(tree, p->parent))
        {
            entry = p;
            if (!instance && p->declaration.instance == d.instance && p->type.ends_with("UiComponent"))
            {
                instance = p;
            }
        }
        // A focused subtree may have no page ancestor. The frozen graph digest
        // covers the chosen local entry and every dependency together.
        auto path = resolve(project, project_entry.empty() ? Path {entry->source.file} : Path {project_entry.native()});
        if (!path)
        {
            return std::unexpected(path.error());
        }
        auto source = UiDocument::load(Path {path->native()});
        if (!source)
        {
            return refused("入口已过期或无法解析");
        }
        auto graph = source->freeze_imports(
            [&](const Path &file)
            {
                return resolve(project, file).has_value();
            });
        if (!graph || graph->dependency_digest() != d.dependency_digest)
        {
            return refused("入口或依赖已过期，未写入");
        }
        auto snapshots   = graph->source_snapshots();
        auto declaration = [&](const InspectionNode &item) -> const UiSourceNode *
        {
            const auto &ref = item.declaration;
            for (const auto &snapshot : snapshots)
            {
                if (snapshot->file != item.source.file || snapshot->digest != ref.digest)
                {
                    continue;
                }
                for (const auto &n : snapshot->nodes)
                {
                    if (n.declaration != UiSourceRange {size_t(ref.begin), size_t(ref.end)} || n.name != item.name)
                    {
                        continue;
                    }
                    if (item.type.ends_with("UiComponent"))
                    {
                        return n.type == ref.component ? &n : nullptr;
                    }
                    if (item.type != n.type && item.type != "Simple.NativeGui." + n.type)
                    {
                        return nullptr;
                    }
                    if (n.component == ref.component)
                    {
                        return &n;
                    }
                    // Projected content is declared by the caller but mounted in the
                    // receiving component. Require its actual invocation above this node.
                    if (project_entry.empty())
                    {
                        return nullptr;
                    }
                    for (auto parent = n.parent; parent; parent = snapshot->nodes[parent - 1].parent)
                    {
                        if (snapshot->nodes[parent - 1].type == ref.component)
                        {
                            return &n;
                        }
                    }
                }
            }
            return nullptr;
        };
        const auto *selected = declaration(node);
        if (!selected || (instance && !declaration(*instance)))
        {
            return refused("导入声明与实例不匹配");
        }
        const auto &site     = instance ? *instance : node;
        auto        relative = [&](const str &file)
        {
            return StudioProject::project_path(fs::u8path(Path {file}.path()).lexically_relative(project));
        };
        Location result;
        result.file     = relative(node.source.file);
        result.type     = selected->type_range;
        result.instance = std::format("实例  {} #{}    {}:{}:{}", d.component, d.instance, relative(site.source.file),
                                      site.source.line, site.source.column);
        for (const auto &snapshot : snapshots)
        {
            result.versions.emplace_back(relative(snapshot->file), snapshot->digest);
            for (const auto &component : snapshot->components)
            {
                if (component.name != d.component)
                {
                    continue;
                }
                if (!result.definition.empty())
                {
                    return refused("存在多个同名组件定义");
                }
                const auto at     = component.name_range.begin;
                const auto line   = 1 + std::count(snapshot->text.begin(), snapshot->text.begin() + at, '\n');
                const auto last   = snapshot->text.rfind('\n', at);
                result.definition = std::format("定义  {}:{}:{}", relative(snapshot->file), line,
                                                at - (last == str::npos ? 0 : last + 1) + 1);
            }
        }
        if (result.definition.empty())
        {
            return refused("无法核对组件定义");
        }
        return result;
    }

    inline std::optional<float> width_value(std::string_view value)
    {
        float number {};
        auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), number);
        if (ec != std::errc {} || end != value.data() + value.size() || !std::isfinite(number) || number < 0)
        {
            return {};
        }
        return number;
    }

    struct Edit
    {
        NativeDesigner::SourceFile file;
        fs::path                   path;
        size_t                     index;
        UiSourceRange              original;
        str                        before;
        str                        after;
        bool                       saved {};

        static Result<Edit> open(const fs::path &project, const InspectionNode &node)
        {
            if (!node.declaration.dependency_digest.empty())
            {
                return refused("导入图只读");
            }
            auto path = resolve(project, Path {node.source.file});
            if (!path)
            {
                return std::unexpected(path.error());
            }
            auto file = NativeDesigner::SourceFile::open(Path {path->native()});
            if (!file)
            {
                return refused("无法读取页面文件");
            }
            auto        source = file->document()->snapshot();
            const auto &d      = node.declaration;
            if (!source || source->digest != d.digest)
            {
                return refused("磁盘源码与运行时版本不同");
            }
            const auto found = std::ranges::find(source->nodes, UiSourceRange {size_t(d.begin), size_t(d.end)},
                                                 &UiSourceNode::declaration);
            if (found == source->nodes.end() || found->component != d.component || found->name != node.name ||
                (node.type != found->type && node.type != "Simple.NativeGui." + found->type))
            {
                return refused("组件或声明范围不匹配");
            }
            if (found->dynamic || std::ranges::any_of(source->nodes,
                                                      [&](const auto &item)
                                                      {
                                                          return item.type == found->component;
                                                      }))
            {
                return refused("动态节点或复用组件仅支持查看");
            }
            const auto &props = found->properties;
            const auto  width = std::ranges::find(props, "Width", &UiSourceProperty::name);
            if (width == props.end() || !width->literal ||
                std::ranges::count(props, "Width", &UiSourceProperty::name) != 1)
            {
                return refused("Width 缺失、重复或使用绑定");
            }
            auto raw = source->text.substr(width->value.begin, width->value.end - width->value.begin);
            if (!node.layout || !node.layout->width || width_value(raw) != node.layout->width)
            {
                return refused("Width 与运行时声明不一致");
            }
            return Edit {std::move(*file), *path, found->id, width->value, std::move(raw)};
        }

        Status preview(str value)
        {
            auto &doc = *file.document();
            if (doc.dirty() || saved)
            {
                return refused("请先撤销当前修改");
            }
            if (!width_value(value) || value == before)
            {
                return refused("请输入不同的非负有限宽度");
            }
            auto snapshot = doc.snapshot();
            auto edit     = doc.set_literal(TypeDB::instance().snapshot(), doc.revision(), index, "Width", value);
            if (!edit)
            {
                return refused("Width 字面量未通过框架校验");
            }
            auto expected = snapshot->text;
            expected.replace(original.begin, original.end - original.begin, value);
            if (doc.text() != expected || !doc.dirty())
            {
                if (doc.dirty())
                {
                    (void)doc.undo();
                }
                return refused("修改超出单个字面量范围");
            }
            after = std::move(value);
            return {};
        }

        Status undo()
        {
            if (!file.document()->undo())
            {
                return refused("没有可撤销的修改");
            }
            if (saved)
            {
                std::swap(before, after);
            }
            else
            {
                after.clear();
            }
            return {};
        }

        Status publish(const fs::path &project, const InspectionNode &node)
        {
            auto resolved = resolve(project, Path {node.source.file});
            if (!resolved || *resolved != path || !file.document()->dirty())
            {
                return refused("路径已变化或没有待确认的差异");
            }
            auto outcome = file.save_current();
            if (!outcome.published())
            {
                return refused(outcome.error && outcome.error->kind == ErrorKind::ExternalModification
                                   ? "文件已被外部修改，未写入"
                                   : "保存失败，未写入");
            }
            saved = true;
            if (outcome.error)
            {
                return refused("已发布，但持久化未确认，请重新打开核对");
            }
            return {};
        }
    };
} // namespace StudioSource
