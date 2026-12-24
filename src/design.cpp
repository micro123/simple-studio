#include "workbench.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <algorithm>

namespace StudioProject
{
    using namespace StudioUi;

    void Workbench::toggle_design()
    {
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (!designing && !active)
        {
            note("请先打开设计文档");
            return;
        }
        if (!designing)
        {
            take(design_surface->set_visibility(Visibility::Visible));
            take(window.set_preview_scope(
                canvas->id(),
                {.foreground = colors.text, .border = colors.border, .accent = colors.focus, .font_size = 15}));
            take(window.set_design_mode(true));
            take(design_button->set_style({.foreground = colors.info_text, .background = colors.info_surface}));
            if (!inspecting)
            {
                toggle_panel("properties");
            }
        }
        else
        {
            take(window.preview_highlight(0));
            take(window.set_design_mode(false));
            take(window.set_preview_scope(0, {}));
            take(design_surface->set_visibility(Visibility::Collapsed));
            take(design_button->set_style({}));
            if (active)
            {
                window.focus(tabs.at(*active).editor->id());
            }
        }
        designing = !designing;
        for (Control *item : {reference_rule, reference_heading, static_cast<Control *>(references)})
        {
            take(item->set_visibility(designing ? Visibility::Collapsed : Visibility::Visible));
        }
        auto tracks = property_tracks;
        if (designing)
        {
            tracks.resize(5);
        }
        take(property_grid->set_grid_rows(std::move(tracks)));
        design_file.reset();
        note(designing ? "设计模式    选择控件或添加子项" : "源码模式");
    }

    void Workbench::sync_design()
    {
        if (!active)
        {
            toggle_design();
            return;
        }
        auto &doc    = *index.files[*active].session.document();
        auto  source = doc.snapshot();
        if (design_file != active || design_revision != doc.revision())
        {
            design_file     = active;
            design_revision = doc.revision();
            design_node     = 0;
            mounted.clear();
            canvas_ready = false;
            take(window.preview_highlight(0));
            take(canvas->set_visibility(Visibility::Collapsed));
            for (auto *b : {insert_node, delete_node, move_up, move_down})
            {
                take(b->set_enabled(false));
            }
            populate(*structure, {});
            if (!source || source->components.size() != 1 || !source->imports.empty() || source->nodes.empty() ||
                std::ranges::any_of(source->nodes, &UiSourceNode::dynamic))
            {
                take(design_status->set_text(source ? "画布需要独立的单组件静态文档，项目预览请按 F7"
                                                    : "请先修复语法错误"));
                report = true;
                return;
            }
            auto frozen = take(doc.parsed_document()).freeze_imports();
            auto shown  = frozen ? canvas->show(*frozen, source->components.front().name)
                                 : Status {std::unexpected(frozen.error())};
            if (!shown)
            {
                take(design_status->set_text("无法挂载    " + shown.error().message));
                report = true;
                return;
            }
            take(canvas->set_visibility(Visibility::Visible));
            take(window.publish_preview_version(doc.revision(), frozen->dependency_generation()));
            auto tree = take(window.inspect({.root = canvas->id()}));
            if (tree.truncated)
            {
                take(design_status->set_text("画布快照不完整，已停止结构编辑"));
                report = true;
                return;
            }
            std::vector<str>    names;
            std::vector<size_t> depths(source->nodes.size() + 1);
            for (auto &node : source->nodes)
            {
                if (node.parent)
                {
                    depths[node.id] = depths[node.parent] + 1;
                }
                names.push_back(str(4 * depths[node.id], ' ') + "\ue612  " +
                                (node.name.empty() ? node.type : node.name + "  ·  " + node.type));
                auto found = std::ranges::find_if(tree.nodes,
                                                  [&](const DiagnosticNode &n)
                                                  {
                                                      return n.origin.source_identity == source->identity &&
                                                             n.origin.source_begin == node.declaration.begin;
                                                  });
                if (found != tree.nodes.end())
                {
                    mounted[node.id] = found->id;
                }
            }
            populate(*structure, std::move(names));
            canvas_ready = true;
        }
        if (!canvas_ready)
        {
            return;
        }
        auto       selection = tabs.at(*active).editor->buffer().selection();
        const auto at        = take(doc.raw_offset(std::min(selection.anchor, selection.caret)));
        size_t     current   = 1;
        for (auto &node : source->nodes)
        {
            if (node.declaration.begin <= at && at < node.declaration.end)
            {
                current = node.id;
            }
        }
        if (current == design_node)
        {
            return;
        }
        design_node          = current;
        const auto &selected = source->nodes[current - 1];
        take(structure->set_selected_key(std::to_string(current - 1)));
        take(structure->reveal(current - 1));
        take(window.preview_highlight(mounted.contains(current) ? mounted.at(current) : 0));
        take(design_status->set_text("设计    " + selected.type + "  " + selected.name + "    ·    " +
                                     std::to_string(source->nodes.size()) + " 个控件"));
        take(delete_node->set_enabled(selected.parent != 0));
        take(move_up->set_enabled(selected.parent && selected.id > selected.parent + 1));
        take(move_down->set_enabled(selected.parent && std::ranges::any_of(source->nodes,
                                                                           [&](const UiSourceNode &n)
                                                                           {
                                                                               return n.parent == selected.parent &&
                                                                                      n.id > current;
                                                                           })));
        take(insert_node->set_enabled(
            doc.check_insert_child(TypeDB::instance().snapshot(), design_revision, current, "Button").has_value()));
        report = true;
    }

    void Workbench::pick_design(size_t node)
    {
        if (!active || design_file != active || !canvas_ready || window.has_text_composition())
        {
            return;
        }
        auto &doc = *index.files[*active].session.document();
        if (design_revision != doc.revision())
        {
            return;
        }
        auto range = doc.snapshot()->nodes.at(node - 1).type_range;
        take(tabs.at(*active).editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
        report = true;
    }

    void Workbench::change_structure(StructureEdit action)
    {
        if (!active || design_file != active || !canvas_ready || !design_node || window.has_text_composition())
        {
            return;
        }
        auto &doc = *index.files[*active].session.document();
        if (doc.revision() != design_revision)
        {
            note("源码已变化，请重新选择");
            return;
        }
        auto   source = doc.snapshot();
        auto   types  = TypeDB::instance().snapshot();
        auto  &node   = source->nodes.at(design_node - 1);
        size_t next   = node.parent;
        Status result;
        if (action == StructureEdit::Insert)
        {
            UiSourceTemplate item {toolbox->selection().front().key};
            if (item.type == "Button" || item.type == "TextBlock")
            {
                item.properties = {
                    {"Text", "\"" + item.type + "\""}
                };
            }
            else if (item.type == "Row" || item.type == "Panel")
            {
                item.properties = {
                    {"MinHeight", "40"}
                };
            }
            auto inserted = doc.insert_template(types, design_revision, node.id, item);
            if (!inserted)
            {
                note(inserted.error().message);
                return;
            }
            next = *inserted;
        }
        else if (action == StructureEdit::Remove)
        {
            result = doc.erase_node(types, design_revision, node.id);
        }
        else
        {
            std::vector<size_t> siblings;
            for (auto &entry : source->nodes)
            {
                if (entry.parent == node.parent)
                {
                    siblings.push_back(entry.id);
                }
            }
            auto pos = std::ranges::find(siblings, node.id);
            if (action == StructureEdit::Up)
            {
                next   = *(pos - 1);
                result = doc.move_before(types, design_revision, node.id, next);
            }
            else
            {
                const auto &after = source->nodes[*(pos + 1) - 1];
                // Source ids are in preorder. The moved node follows the whole sibling subtree.
                next              = node.id + std::ranges::count_if(source->nodes,
                                                                    [&](const auto &n)
                                                                    {
                                                           return n.declaration.begin >= after.declaration.begin &&
                                                                  n.declaration.end <= after.declaration.end;
                                                                    });
                result            = doc.move_before(types, design_revision, after.id, node.id);
            }
        }
        if (!result)
        {
            note(result.error().message);
            return;
        }
        auto *editor = tabs.at(*active).editor;
        take(editor->synchronize_document());
        auto range = doc.snapshot()->nodes.at(next - 1).type_range;
        take(editor->select({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end))}));
        edited = true;
        window.invalidate_close_approval();
        window.focus(structure->id());
    }
} // namespace StudioProject
