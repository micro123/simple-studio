#include "design_model.hpp"
#include "source.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <format>

namespace StudioProject
{
    namespace fs = std::filesystem;
    using StudioSource::refused;

    DesignSnapshot::~DesignSnapshot()
    {
        std::error_code ec;
        if (!directory.empty())
        {
            fs::remove_all(directory, ec);
        }
    }

    Path DesignSnapshot::path(const File &file) const
    {
        return Path {directory.native()} / file.name;
    }

    Status DesignSnapshot::stage(const Index &index)
    {
        if (index.imports_changed)
        {
            return refused("导入已更改，请先保存并按 F5 重新读取");
        }
        for (const auto &file : index.files)
        {
            if (!file.page() || !file.present())
            {
                continue;
            }
            if (auto error = file.session.document()->error())
            {
                return refused(file.name + "  " + error->message);
            }
            for (const auto &item : file.session.document()->snapshot()->imports)
            {
                const auto &key  = item.path;
                const auto &edge = file.imports.at(key);
                if (edge.target)
                {
                    continue;
                }
                const auto &text  = file.session.document()->text();
                auto        pos   = std::min(text.size(), item.literal.begin);
                auto        start = text.rfind('\n', pos);
                return refused(std::format("{}:{}:{}  {}  {}", file.name,
                                           1 + std::count(text.begin(), text.begin() + pos, '\n'), pos - start, key,
                                           edge.problem));
            }
        }
        std::error_code ec;
        auto            tmp = fs::temp_directory_path(ec) / ("studio-design-" + Guid {}.to_string());
        if (ec || !fs::create_directory(tmp, ec))
        {
            return refused("无法创建画布快照");
        }
        directory = tmp;
        fs::permissions(directory, fs::perms::owner_all, ec);
        if (ec)
        {
            return refused("无法隔离画布快照");
        }
        for (const auto &file : index.files)
        {
            if (!file.page() || !file.present())
            {
                continue;
            }
            const auto out = directory / fs::path(std::u8string(file.name.begin(), file.name.end()));
            fs::create_directories(out.parent_path(), ec);
            if (ec)
            {
                return refused("无法创建画布目录");
            }
            std::ofstream stream(out, std::ios::binary);
            stream << file.session.document()->text();
            stream.close();
            if (!stream)
            {
                return refused("无法生成画布快照  " + file.name);
            }
        }
        return {};
    }

    Result<std::unique_ptr<UiSourceBuffer>> DesignSnapshot::candidate(const File &file) const
    {
        return UiSourceBuffer::create(file.session.document()->text(), path(file).to_string());
    }

    Result<UiDocument> DesignSnapshot::freeze(const File &file) const
    {
        auto page = UiDocument::load(path(file));
        if (!page)
        {
            return std::unexpected(page.error());
        }
        return page->freeze_imports(
            [this](const Path &p)
            {
                return StudioSource::resolve(directory, p).has_value();
            });
    }

    Status replace_source(UiSourceBuffer &doc, u64 revision, const str &text)
    {
        UiSourceReplacement replacement {
            {0, doc.text().size()},
            doc.text(),
            text
        };
        return doc.apply(revision, {&replacement, 1});
    }

    // All intermediate edits run on a private buffer. Publish a single history entry only on success.
    Result<size_t> place_node(UiSourceBuffer &doc, size_t moving, const Placement &place, const str &type)
    {
        auto src   = doc.snapshot();
        auto types = TypeDB::instance().snapshot();
        if (!src || place.parent == 0 || place.parent > src->nodes.size() || moving > src->nodes.size())
        {
            return refused("选区已变化");
        }
        for (auto root : {moving, place.parent})
        {
            for (auto id = root; id; id = src->nodes.at(id - 1).parent)
            {
                if (src->nodes.at(id - 1).dynamic)
                {
                    return refused("动态模板结构请定位源码后编辑");
                }
            }
        }
        auto   parent = place.parent;
        size_t id     = moving;
        if (!moving)
        {
            UiSourceTemplate value {type};
            if (auto preset = templates.find(type); preset != templates.end())
            {
                value = preset->second;
            }
            else if (type == "GridColumn" || type == "TabItem")
            {
                const bool    column = type == "GridColumn";
                std::set<str> used;
                for (const auto &node : src->nodes)
                {
                    if (node.parent != parent)
                    {
                        continue;
                    }
                    auto key = doc.read_literal(types, doc.revision(), node.id, column ? "Id" : "Key");
                    if (!key)
                    {
                        return refused("请先在源码确认动态集合键");
                    }
                    used.insert(column ? std::to_string(key->value<unsigned>()) : key->value<str>());
                }
                unsigned next = 1;
                while (used.contains((column ? "" : "page") + std::to_string(next)))
                {
                    ++next;
                }
                const auto n = std::to_string(next);
                if (column)
                {
                    value.properties = {
                        {"Id",    n                 },
                        {"Field", n                 },
                        {"Title", "\"列 " + n + "\""},
                        {"Width", "96"              }
                    };
                }
                else
                {
                    value.properties = {
                        {"Key",    "\"page" + n + "\"" },
                        {"Header", "\"页签 " + n + "\""}
                    };
                }
            }
            else if (type == "MenuItem" || type == "MenuButton")
            {
                value.properties.emplace_back("Text", type == "MenuItem" ? "\"新命令\"" : "\"菜单\"");
            }
            else if (type == "Button" || type == "TextBlock")
            {
                value.properties.emplace_back("Text", "\"" + type + "\"");
            }
            if (type == "Panel" || type == "Row" || type == "Grid" || type == "Canvas")
            {
                value.properties.emplace_back("MinHeight", "40");
            }
            auto inserted = doc.insert_template(types, doc.revision(), parent, value);
            if (!inserted)
            {
                return std::unexpected(inserted.error());
            }
            id = *inserted;
        }
        else if (place.duplicate)
        {
            auto copy = doc.copy_node(types, doc.revision(), moving);
            if (!copy)
            {
                return std::unexpected(copy.error());
            }
            auto pasted = doc.paste_child(types, doc.revision(), parent, *copy);
            if (!pasted)
            {
                return std::unexpected(pasted.error());
            }
            id = *pasted;
        }
        else if (src->nodes[moving - 1].parent != parent)
        {
            auto &node = src->nodes[moving - 1];
            if (!node.parent)
            {
                return refused("根控件不能移动到其他容器");
            }
            auto moved = doc.move_node(types, doc.revision(), moving, parent);
            if (!moved)
            {
                return std::unexpected(moved.error());
            }
            if (moving < parent)
            {
                parent -= std::ranges::count_if(src->nodes,
                                                [&](auto &item)
                                                {
                                                    return item.declaration.begin >= node.declaration.begin &&
                                                           item.declaration.end <= node.declaration.end;
                                                });
            }
            id = 0;
            for (auto &item : doc.snapshot()->nodes)
            {
                if (item.parent == parent)
                {
                    id = item.id;
                }
            }
            if (!id)
            {
                return refused("移动后未找到目标");
            }
        }
        if (!place.attributes.empty())
        {
            auto status = doc.set_literals(types, doc.revision(), id, place.attributes);
            if (!status)
            {
                return std::unexpected(status.error());
            }
        }
        if (place.slot != SIZE_MAX)
        {
            std::vector<size_t> order;
            size_t              current = SIZE_MAX;
            for (const auto &node : doc.snapshot()->nodes)
            {
                if (node.parent == parent)
                {
                    if (node.id == id)
                    {
                        current = order.size();
                    }
                    else
                    {
                        order.push_back(node.id);
                    }
                }
            }
            auto slot = std::min(order.size(), place.slot);
            if (slot == current)
            {
                return id;
            }
            order.insert(order.begin() + slot, id);
            auto status = doc.reorder_children(types, doc.revision(), parent, order);
            if (!status)
            {
                return std::unexpected(status.error());
            }
            for (auto &node : doc.snapshot()->nodes)
            {
                if (node.parent == parent && slot-- == 0)
                {
                    return node.id;
                }
            }
            return refused("排序后未找到目标");
        }
        return id;
    }

    Result<std::vector<size_t>> move_tree_nodes(UiSourceBuffer &doc, std::vector<size_t> ids, size_t target,
                                                TreeDrop edge)
    {
        auto        src         = doc.snapshot();
        const auto &destination = src->nodes.at(target - 1);
        const auto  parent      = edge == TreeDrop::Inside ? target : destination.parent;
        if (!parent || ids.empty())
        {
            return refused("不能在根控件旁放置");
        }
        std::ranges::sort(ids);
        std::vector<size_t> roots;
        for (auto id : ids)
        {
            const auto &node = src->nodes.at(id - 1);
            if (!node.parent || node.dynamic || destination.dynamic || node.component != destination.component)
            {
                return refused("只能移动同一组件中的静态子控件");
            }
            if (destination.declaration.begin >= node.declaration.begin &&
                destination.declaration.end <= node.declaration.end)
            {
                return refused("不能放到自身或后代中");
            }
            if (roots.empty() || src->nodes[roots.back() - 1].declaration.end <= node.declaration.begin)
            {
                roots.push_back(id);
            }
        }
        // Node IDs follow preorder. Mirror each move of a contiguous subtree, including anonymous nodes.
        std::vector<size_t> order;
        for (auto &node : src->nodes)
        {
            order.push_back(node.id);
        }
        auto locate = [&](size_t original) -> size_t
        {
            return std::ranges::find(order, original) - order.begin() + 1;
        };
        auto end_of = [&](size_t id)
        {
            auto current = doc.snapshot();
            auto last    = id;
            while (last < current->nodes.size() &&
                   current->nodes[last].declaration.end <= current->nodes[id - 1].declaration.end)
            {
                ++last;
            }
            return last;
        };
        const auto types = TypeDB::instance().snapshot();
        for (auto id : roots)
        {
            if (src->nodes[id - 1].parent == parent)
            {
                continue;
            }
            auto from = locate(id), to = locate(parent);
            auto last = end_of(from), insert = end_of(to);
            auto result = doc.move_node(types, doc.revision(), from, to);
            if (!result)
            {
                return std::unexpected(result.error());
            }
            auto begin = order.begin();
            if (insert < from)
            {
                std::rotate(begin + insert, begin + from - 1, begin + last);
            }
            else
            {
                std::rotate(begin + from - 1, begin + last, begin + insert);
            }
        }
        auto                container = locate(parent);
        std::vector<size_t> siblings;
        size_t              slot = 0;
        for (auto &node : doc.snapshot()->nodes)
        {
            if (node.parent != container || std::ranges::binary_search(roots, order[node.id - 1]))
            {
                continue;
            }
            if (order[node.id - 1] == target)
            {
                slot = siblings.size() + (edge == TreeDrop::After);
            }
            siblings.push_back(node.id);
        }
        if (edge == TreeDrop::Inside)
        {
            slot = siblings.size();
        }
        for (auto id : roots)
        {
            siblings.insert(siblings.begin() + slot++, locate(id));
        }
        size_t primary = container + 1;
        for (size_t i = 0; i < slot - roots.size(); ++i)
        {
            primary += end_of(siblings[i]) - siblings[i] + 1;
        }
        std::vector<size_t> moved;
        for (size_t i = slot - roots.size(); i < slot; ++i)
        {
            moved.push_back(primary);
            primary += end_of(siblings[i]) - siblings[i] + 1;
        }
        auto result = doc.reorder_children(types, doc.revision(), container, siblings);
        if (!result)
        {
            return std::unexpected(result.error());
        }
        return moved;
    }

    Status arrange_canvas(UiSourceBuffer &doc, std::vector<CanvasItem> items, bool horizontal, CanvasArrange mode)
    {
        const bool distribute = mode == CanvasArrange::Distribute;
        if (items.size() < (distribute ? 3 : 2))
        {
            return refused("对齐至少需要两个控件，等距分布至少需要三个控件");
        }
        auto start = [horizontal](const CanvasItem &item)
        {
            return horizontal ? item.bounds.x : item.bounds.y;
        };
        auto size = [horizontal](const CanvasItem &item)
        {
            return horizontal ? item.bounds.width : item.bounds.height;
        };
        float gap = 0;
        if (distribute)
        {
            std::ranges::stable_sort(items, {}, start);
            float space = start(items.back()) - start(items.front());
            for (size_t i = 0; i + 1 < items.size(); ++i)
            {
                space -= size(items[i]);
            }
            if (space < 0)
            {
                return refused("首尾之间空间不足，请先移开两端控件");
            }
            gap = space / float(items.size() - 1);
        }
        const float fraction = mode == CanvasArrange::Center ? .5f : mode == CanvasArrange::End ? 1.f : 0.f;
        const auto &anchor   = items.front();
        float       target   = start(anchor);
        std::vector<UiSourceLiteralEdit> changes;
        for (size_t i = 1; i < items.size() - size_t(distribute); ++i)
        {
            const auto &item = items[i];
            if (distribute)
            {
                target += size(items[i - 1]) + gap;
            }
            else
            {
                target = start(anchor) + (size(anchor) - size(item)) * fraction;
            }
            float shift = target - start(item);
            if (std::abs(shift) < .001f)
            {
                continue;
            }
            float value = (horizontal ? item.offset.x : item.offset.y) + shift;
            if (value < -.001f)
            {
                return refused("对齐后坐标为负，请调整主选项位置或外边距");
            }
            changes.push_back({item.node,
                               {{horizontal ? "Canvas.X" : "Canvas.Y",
                                 std::format("{}", std::round(std::max(0.f, value) * 1000.f) / 1000.f)}}});
        }
        if (changes.empty())
        {
            return {};
        }
        return doc.set_node_literals(TypeDB::instance().snapshot(), doc.revision(), changes);
    }

    Status edit_tracks(UiSourceBuffer &doc, size_t grid, bool columns, std::vector<GridTrack> tracks,
                       std::optional<size_t> removed)
    {
        if (tracks.empty())
        {
            return refused("至少保留一条轨道");
        }
        const auto                       types = TypeDB::instance().snapshot();
        std::vector<UiSourceLiteralEdit> changes;
        if (removed)
        {
            const str pos  = columns ? "Grid.Column" : "Grid.Row";
            const str span = pos + "Span";
            for (const auto &child : doc.snapshot()->nodes)
            {
                if (child.parent != grid)
                {
                    continue;
                }
                auto index = doc.read_literal(types, doc.revision(), child.id, pos);
                if (!index)
                {
                    return refused("删除前请为所有子项指定静态行列位置");
                }
                auto start = index->value<std::optional<unsigned>>();
                if (!start)
                {
                    return refused("自动放置的子项需先指定位置");
                }
                auto range = doc.property_declarations(types, doc.revision(), child.id, span);
                if (!range)
                {
                    return std::unexpected(range.error());
                }
                unsigned length = 1;
                if (!range->empty())
                {
                    auto value = doc.read_literal(types, doc.revision(), child.id, span);
                    if (!value)
                    {
                        return refused("跨度不是静态值");
                    }
                    length = value->value<unsigned>();
                }
                if (*start > *removed)
                {
                    changes.push_back({child.id, {{pos, std::to_string(*start - 1)}}});
                }
                else if (*start + length > *removed)
                {
                    if (length == 1)
                    {
                        return refused("该轨道仍有独占子项，请先移走控件");
                    }
                    changes.push_back({child.id, {{span, std::to_string(length - 1)}}});
                }
            }
        }
        Any value;
        if (!any_cast<str>(Any {std::move(tracks)}, value))
        {
            return refused("无法生成网格轨道声明");
        }
        changes.push_back({grid, {{columns ? "ColumnSpec" : "RowSpec", "\"" + value.value<str>() + "\""}}});
        return doc.set_node_literals(types, doc.revision(), changes);
    }

    Result<Extraction> extract(const Index &index, size_t owner, size_t node, str name,
                               const DesignSnapshot &projection)
    {
        auto &file   = index.files.at(owner);
        auto &origin = *file.session.document();
        auto  source = origin.snapshot();
        if (!source || !node || node > source->nodes.size() || !source->nodes[node - 1].parent)
        {
            return refused("请选择非根静态子树");
        }
        if (name.empty() || name.size() > 80 ||
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != str::npos)
        {
            return refused("请使用字母、数字或下划线命名组件");
        }
        for (auto &part : index.files)
        {
            if (!part.page())
            {
                continue;
            }
            auto snapshot = part.session.document()->snapshot();
            if (!snapshot ||
                std::ranges::find(snapshot->components, name, &UiSourceComponent::name) != snapshot->components.end())
            {
                return refused("组件名重复或文档无效");
            }
        }
        auto copy = projection.candidate(file);
        if (!copy)
        {
            return std::unexpected(copy.error());
        }
        auto &draft  = **copy;
        auto  status = draft.extract_component(TypeDB::instance().snapshot(), draft.revision(), node, name);
        if (!status)
        {
            return std::unexpected(status.error());
        }
        auto parsed = draft.snapshot();
        auto found  = std::ranges::find(parsed->components, name, &UiSourceComponent::name);
        if (found == parsed->components.end())
        {
            return refused("未找到提取结果");
        }
        const str newline = origin.text().contains("\r\n") ? "\r\n" : "\n";
        str       definition =
            draft.text().substr(found->declaration.begin, found->declaration.end - found->declaration.begin) + newline;
        auto instance = std::ranges::find(parsed->nodes, name, &UiSourceNode::type);
        if (instance == parsed->nodes.end())
        {
            return refused("未找到组件调用");
        }
        const auto range = source->nodes[node - 1].declaration;
        str        call =
            draft.text().substr(instance->declaration.begin, instance->declaration.end - instance->declaration.begin);
        auto changed = origin.text();
        changed.replace(range.begin, range.end - range.begin, call);
        str import = "import \"" + name + ".gui\";";
        changed.insert(changed.starts_with("\xef\xbb\xbf") ? 3 : 0, import + newline);
        auto validate = UiDocument::parse(changed);
        if (!validate)
        {
            return std::unexpected(validate.error());
        }
        auto component = UiDocument::parse(definition);
        if (!component)
        {
            return std::unexpected(component.error());
        }
        auto relative = file.name.substr(0, file.name.rfind('/') + 1) + name + ".gui";
        auto diff = file.name + "\n+ " + import + "\n− " + origin.text().substr(range.begin, range.end - range.begin) +
                    "\n+ " + call + "\n\n+ " + relative + "\n" + definition;
        return Extraction {owner, origin.revision(), name, relative, origin.text(), changed, definition, diff};
    }
} // namespace StudioProject
