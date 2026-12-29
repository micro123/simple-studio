#pragma once
#include <libsimple/reflection/data/tree_view.hpp>
#include <algorithm>
#include <map>

namespace StudioProject
{
    class ProjectFileTree final: public Simple::ITreeView
    {
    public:
        using Id = Simple::TreeNodeId;

        struct Row
        {
            Simple::str     path, label;
            std::vector<Id> children;
        };

        struct Snapshot final: Simple::ITreeSnapshot
        {
            u64                   revision {};
            std::map<u64, Row>    rows;
            std::vector<Id>       roots;
            Simple::SequenceField field {1, "Name", Simple::get_type_id<Simple::str>(), false};

            Simple::TreeSnapshotInfo info() const noexcept override
            {
                return {
                    {72, 1},
                    revision,
                    revision,
                    0
                };
            }

            std::span<const Simple::SequenceField> fields() const noexcept override
            {
                return {&field, 1};
            }

            bool supports_item() const noexcept override
            {
                return false;
            }

            Simple::Result<Simple::TreeChildrenWindow> read_children(Simple::TreeReadRequest request) const override
            {
                if (request.include_item ||
                    std::ranges::any_of(request.fields,
                                        [](auto field)
                                        {
                                            return field != 1;
                                        }) ||
                    (request.parent && !rows.contains(request.parent->low)))
                {
                    return std::unexpected(
                        Simple::Error {Simple::ErrorKind::InvalidArgument, "studio.files", 0, "无效的项目树读取"});
                }
                const auto                &children = request.parent ? rows.at(request.parent->low).children : roots;
                Simple::TreeChildrenWindow window {info(), request.parent, request.first_child, children.size(), {}};
                for (auto i = request.first_child; i < children.size() && window.nodes.size() < request.node_count; ++i)
                {
                    const auto       id  = children[i];
                    const auto      &row = rows.at(id.low);
                    Simple::TreeNode node {.id       = id,
                                           .children = row.children.empty() ? Simple::TreeChildHint::None
                                                                            : Simple::TreeChildHint::MayHaveChildren};
                    for (auto unused : request.fields)
                    {
                        (void)unused;
                        node.cells.push_back({Simple::Any {row.label}});
                    }
                    window.nodes.push_back(std::move(node));
                }
                return window;
            }
        };

        std::map<Simple::str, Id>          ids;
        Simple::Ref<Snapshot>              snapshot;
        std::map<Simple::str, Simple::str> labels;

        Simple::Result<Simple::Ref<const Simple::ITreeSnapshot>> acquire_snapshot() const override
        {
            return Simple::Ref<const Simple::ITreeSnapshot> {snapshot};
        }

        void publish(std::map<Simple::str, Simple::str> next)
        {
            auto data      = Simple::make_ref<Snapshot>();
            data->revision = snapshot ? snapshot->revision + 1 : 1;
            for (const auto &[path, label] : next)
            {
                auto [node, inserted] = ids.try_emplace(path, Id {0, ids.size() + 1});
                data->rows.emplace(node->second.low, Row {path, label, {}});
            }
            for (const auto &[path, label] : next)
            {
                const auto file     = path.ends_with('/') ? path.substr(0, path.size() - 1) : path;
                const auto slash    = file.rfind('/');
                auto      &children = slash == Simple::str::npos
                                          ? data->roots
                                          : data->rows.at(ids.at(file.substr(0, slash + 1)).low).children;
                children.push_back(ids.at(path));
            }
            auto order = [&](const auto &a, const auto &b)
            {
                const auto &left = data->rows.at(a.low).path, &right = data->rows.at(b.low).path;
                if (left.ends_with('/') != right.ends_with('/'))
                {
                    return left.ends_with('/');
                }
                return left < right;
            };
            std::ranges::sort(data->roots, order);
            for (auto &[id, row] : data->rows)
            {
                std::ranges::sort(row.children, order);
            }
            snapshot = std::move(data);
            labels   = std::move(next);
        }

        Simple::str path(Id id) const
        {
            const auto found = snapshot->rows.find(id.low);
            return found == snapshot->rows.end() ? Simple::str {} : found->second.path;
        }
    };
} // namespace StudioProject
