#include "workbench.hpp"
#include "layout_inspector.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/reflection/refl/type_db.hpp>
#include <fstream>

namespace StudioProject
{
    using namespace StudioUi;

    bool Workbench::canvas_running() const
    {
        return preview && preview->editing && !*preview->editing;
    }

    void Workbench::canvas_command(const nlohmann::json &message)
    {
        if (!preview || !preview->editing)
        {
            return;
        }
        if (!preview->failure.empty())
        {
            return;
        }
        const auto bytes = message.dump().size();
        if (!preview->metrics.accepts(bytes))
        {
            preview->failure = "预览命令过载，草稿已保留，请重启";
            return;
        }
        StudioCanvas::publish(preview->snapshot, "command-" + std::to_string(preview->metrics.sent + 1) + ".json",
                              message);
        preview->metrics.published(bytes, SteadyClock::now());
    }

    const StudioCanvas::Node *Workbench::canvas_node(NodeId id) const
    {
        if (!preview || !preview->frame)
        {
            return nullptr;
        }
        const auto &nodes = preview->frame->nodes;
        auto        found = std::ranges::find(nodes, id,
                                              [](const auto &node)
                                              {
                                           return node.view.id;
                                              });
        return found == nodes.end() ? nullptr : &*found;
    }

    Result<Any> Workbench::canvas_value(NodeId id, const UiPropertyInfo &property) const
    {
        auto node = canvas_node(id);
        if (!node || !node->values.contains(property.name))
        {
            return std::unexpected(Error {ErrorKind::NotFound, "studio.canvas", 0, "宿主未提供当前属性值"});
        }
        // Reuse the formal literal parser and its registered conversion, including optional and domain values.
        auto buffer = UiSourceBuffer::create("component Main { " + node->view.origin.type + " { " + property.name +
                                             ": " + node->values.at(property.name) + "; } }");
        if (!buffer)
        {
            return std::unexpected(buffer.error());
        }
        return (*buffer)->read_literal(TypeDB::instance().snapshot(), (*buffer)->revision(), 1, property.name);
    }

    void Workbench::canvas_validated(u64 serial)
    {
        const auto path     = preview->snapshot / ("validation-" + std::to_string(serial) + ".json");
        auto       response = StudioCanvas::consume(path);
        if (!preview->edit || preview->edit->request != serial)
        {
            return;
        }
        auto edit = std::move(*preview->edit);
        preview->edit.reset();
        const bool inline_request = inline_edit && inline_edit->request == serial;
        const bool layout_request = layout_inspector && layout_inspector->pending_request == serial &&
                                    layout_inspector->pending_session == preview->snapshot;
        if (layout_request)
        {
            layout_inspector->pending_request = 0;
        }
        if (!active || *active != edit.file || !current_design() ||
            index.files[edit.file].session.document()->revision() != edit.revision)
        {
            if (inline_request)
            {
                inline_edit->submitting = false;
                inline_edit->request    = 0;
                take(inline_text->set_read_only(false));
                take(inline_status->set_text("当前状态无法提交，文本已保留，请结束输入后重试"));
            }
            if (layout_request)
            {
                take(layout_inspector->status->set_text("源码或选区已变化，本次修改未接纳，请刷新"));
            }
            note("源码或选中文档已变化，本次修改未接纳，请重试");
            take(properties->set_enabled(true));
            if (current_design() && design_node)
            {
                refresh_attributes();
            }
            return;
        }
        if (!response.at("accepted").get<bool>())
        {
            preview_note("属性未应用：" + response.at("message").get<str>());
            if (layout_request)
            {
                take(layout_inspector->status->set_text("修改未通过验证：" + response.at("message").get<str>()));
            }
            if (inline_request)
            {
                inline_edit->submitting = false;
                inline_edit->request    = 0;
                take(inline_text->set_read_only(false));
                take(inline_status->set_text(response.at("message").get<str>()));
            }
            take(properties->set_enabled(true));
            refresh_attributes();
            return;
        }
        preview->validated = true;
        commit_design(edit.text, edit.node);
        preview->validated = false;
        if (layout_request)
        {
            take(layout_inspector->status->set_text(
                index.files[edit.file].session.document()->revision() != edit.revision ? "已接纳本地草稿；Ctrl+Z可撤销"
                                                                                       : "当前状态未接纳修改，请刷新"));
        }
        if (edited)
        {
            if (inline_request)
            {
                cancel_inline_text();
            }
            keep_selection = std::move(edit.selection);
        }
    }

    void Workbench::canvas_frame(u64 serial)
    {
        auto       path    = preview->snapshot / ("frame-" + std::to_string(serial) + ".json");
        auto       frame   = StudioCanvas::consume(path, &preview->metrics.semantic_bytes).get<StudioCanvas::Frame>();
        const bool changed = !preview->frame || preview->frame->stamp != frame.stamp ||
                             preview->frame->sources != frame.sources || preview->frame->version != frame.version;
        if (!preview->frame || preview->frame->running != frame.running || preview->frame->picking != frame.picking)
        {
            take(canvas_pick_button->set_enabled(frame.running));
            take(canvas_pick_button->set_style(
                frame.picking ? StylePatch {.foreground = colors.info_text, .background = colors.info_surface}
                              : StylePatch {}));
        }
        preview->frame = std::make_shared<StudioCanvas::Frame>(std::move(frame));
        if (changed || !canvas_ready)
        {
            map_canvas();
        }
        confirm_canvas_version();
    }

    void Workbench::map_canvas()
    {
        if (!preview || !preview->frame || !active || !projection || design_file != active)
        {
            return;
        }
        auto       &frame = *preview->frame;
        const auto &file  = index.files[*active];
        if (!canvas_running() && preview->page != file.name)
        {
            preview_retarget = true;
            canvas_ready     = false;
            return;
        }
        for (const auto &[name, digest] : frame.sources)
        {
            auto file = std::ranges::find(index.files, name, &File::name);
            if (file == index.files.end() || !file->session.document()->snapshot() ||
                file->session.document()->snapshot()->digest != digest)
            {
                return;
            }
        }
        auto source = file.session.document()->snapshot();
        if (!source || !frame.sources.contains(file.name) || frame.sources.at(file.name) != source->digest)
        {
            return;
        }
        if (preview->texture_version != preview->source || frame.version != preview->source)
        {
            return;
        }
        const bool first = !canvas_ready;
        take(canvas->set_layout({.width = frame.size.x, .height = frame.size.y}));
        take(native_canvas->set_layout({.width = frame.size.x, .height = frame.size.y}));
        auto sample =
            canvas_sample({.max_nodes = 4096, .max_depth = 128, .max_bytes = 4 * 1024 * 1024, .root = canvas->id()});
        if (!sample)
        {
            canvas_ready = false;
            if (sample.error().kind == ErrorKind::Stale && !canvas_mapping_layout.connected())
            {
                const auto snapshot   = preview->snapshot;
                const auto version    = preview->source;
                canvas_mapping_layout = take(window.presented.connect(
                    [this, snapshot, version](const FrameStatistics &)
                    {
                        canvas_mapping_layout.disconnect();
                        pending.push_back(
                            [this, snapshot, version]
                            {
                                if (preview && preview->snapshot == snapshot && preview->source == version &&
                                    !canvas_ready)
                                {
                                    map_canvas();
                                    confirm_canvas_version();
                                }
                            });
                    }));
                window.request_redraw();
            }
            return;
        }
        canvas_mapping_layout.disconnect();
        design_tree = std::move(*sample);
        mounted.clear();
        hit_nodes.clear();
        for (const auto &node : frame.nodes)
        {
            const auto &origin = node.view.origin;
            if (origin.source.file != file.name || origin.source_digest != source->digest)
            {
                continue;
            }
            auto found = std::ranges::find(source->nodes, origin.source_begin,
                                           [](const auto &declaration)
                                           {
                                               return declaration.declaration.begin;
                                           });
            if (found == source->nodes.end() || found->declaration.end != origin.source_end || found->dynamic)
            {
                continue;
            }
            mounted.try_emplace(found->id, node.view.id);
            hit_nodes.emplace(node.view.id, found->id);
        }
        design_generation = frame.stamp.dependencies;
        canvas_ready      = true;
        update_canvas_semantics();
        native_canvas->set_connected(true);
        preview->mapped_serial = frame.stamp.frame;
        if (first)
        {
            log_preview("canvas_mapped", {
                                             {"nodes",  mounted.size()   },
                                             {"frame",  frame.stamp.frame},
                                             {"width",  frame.size.x     },
                                             {"height", frame.size.y     }
            });
        }
        if (first)
        {
            if (!canvas_running())
            {
                for (const auto &[source, live] : mounted)
                {
                    if (source < tree_keys.size() && tabs.at(*active).canvas_hidden.contains(tree_keys[source]))
                    {
                        canvas_command({
                            {"op",    "hidden"},
                            {"node",  live    },
                            {"value", true    }
                        });
                    }
                }
            }
            take(properties->set_enabled(true));
            take(mount_message->set_visibility(Visibility::Collapsed));
            if (current_design() && design_node)
            {
                decorate();
            }
        }
        metrics_pending = true;
    }

    PreviewStamp Workbench::canvas_stamp() const
    {
        if (!canvas_ready || !preview || !preview->frame)
        {
            return {};
        }
        auto stamp     = preview->frame->stamp;
        stamp.revision = design_revision;
        return stamp;
    }

    Result<DiagnosticSnapshot> Workbench::canvas_sample(DiagnosticOptions options) const
    {
        // The viewport/root remain ordinary Studio controls; page nodes belong exclusively to the worker.
        auto local = window.inspect({.root = options.root == viewport->id() ? viewport->id() : native_canvas->id()});
        if (!local)
        {
            return std::unexpected(local.error());
        }
        DiagnosticSnapshot result;
        if (options.root == viewport->id() && !local->nodes.empty())
        {
            result.nodes.push_back(local->nodes.front());
        }
        auto placement = window.inspect({.root = native_canvas->id()});
        if (!placement || placement->nodes.empty() || !preview || !preview->frame)
        {
            return result;
        }
        if (!placement->nodes.front().has_layout)
        {
            return std::unexpected(Error {ErrorKind::Stale, "studio.canvas", 0, "等待画布成功布局"});
        }
        const auto bounds = placement->nodes.front().bounds, clip = placement->nodes.front().clip;
        const auto factor    = bounds.width / preview->frame->size.x;
        auto       translate = [&](Rect r)
        {
            r = {bounds.x + r.x * factor, bounds.y + r.y * factor, r.width * factor, r.height * factor};
            return r;
        };
        auto source = [&](UiSourceLocation &location)
        {
            auto relative = std::filesystem::u8path(location.file).lexically_relative(preview->snapshot);
            if (!relative.empty() && *relative.begin() == "next")
            {
                relative = relative.lexically_relative("next");
            }
            str name = project_path(relative);
            if (std::ranges::find(index.files, location.file, &File::name) != index.files.end())
            {
                name = location.file;
            }
            auto file = std::ranges::find(index.files, name, &File::name);
            if (file != index.files.end() && projection)
            {
                location.file = projection->path(*file).to_string();
            }
        };
        std::set<NodeId> included;
        const bool       all = !options.root || options.root == canvas->id() || options.root == viewport->id();
        for (const auto &entry : preview->frame->nodes)
        {
            auto node = entry.view;
            if (!all && node.id != options.root && !included.contains(node.parent))
            {
                continue;
            }
            included.insert(node.id);
            node.bounds = translate(node.bounds);
            node.clip   = translate(node.clip);
            auto x = std::max(node.clip.x, clip.x), y = std::max(node.clip.y, clip.y);
            node.clip = {x, y, std::max(0.f, std::min(node.clip.x + node.clip.width, clip.x + clip.width) - x),
                         std::max(0.f, std::min(node.clip.y + node.clip.height, clip.y + clip.height) - y)};
            source(node.origin.source);
            for (auto &origin : node.style_origins)
            {
                source(origin.source);
            }
            for (auto &contribution : node.style_contributions)
            {
                source(contribution.origin.source);
            }
            for (auto &binding : node.bindings)
            {
                source(binding.source);
            }
            for (auto &property : node.properties)
            {
                source(property.declaration);
            }
            result.nodes.push_back(std::move(node));
        }
        return result;
    }

    NodeId Workbench::canvas_hit(Point p) const
    {
        auto sample = canvas_sample({.root = canvas->id()});
        if (!sample)
        {
            return 0;
        }
        for (auto it = sample->nodes.rbegin(); it != sample->nodes.rend(); ++it)
        {
            if (it->has_layout && it->visibility == Visibility::Visible && it->bounds.contains(p) &&
                it->clip.contains(p))
            {
                return it->id;
            }
        }
        return 0;
    }

    Result<PreviewLayout> Workbench::canvas_layout(NodeId id) const
    {
        auto node = canvas_node(id);
        if (!node || !node->geometry)
        {
            return std::unexpected(Error {ErrorKind::NotFound, "studio.canvas", 0, "宿主没有当前容器布局"});
        }
        auto result = *node->geometry;
        auto sample = window.inspect({.root = native_canvas->id()});
        if (!sample || sample->nodes.empty() || !sample->nodes.front().has_layout)
        {
            return std::unexpected(Error {ErrorKind::Stale, "studio.canvas", 0, "画布未呈现"});
        }
        auto       bounds    = sample->nodes.front().bounds;
        const auto factor    = bounds.width / preview->frame->size.x;
        auto       translate = [&](Rect &r)
        {
            r = {bounds.x + r.x * factor, bounds.y + r.y * factor, r.width * factor, r.height * factor};
        };
        translate(result.content);
        translate(result.clip);
        for (auto &r : result.columns)
        {
            translate(r);
        }
        for (auto &r : result.rows)
        {
            translate(r);
        }
        result.stamp = canvas_stamp();
        result.local_scale.x *= factor;
        result.local_scale.y *= factor;
        return result;
    }

    Status Workbench::canvas_selection(std::span<const NodeId> nodes, PreviewResizeHandles handles)
    {
        canvas_command({
            {"op", "selection"},
            {"nodes", std::vector<NodeId>(nodes.begin(), nodes.end())},
            {"handles", handles}
        });
        return {};
    }

    Status Workbench::canvas_highlight(NodeId node, PreviewResizeHandles handles)
    {
        return node ? canvas_selection(std::span(&node, 1), handles) : canvas_selection({}, handles);
    }

    Status Workbench::canvas_outline(std::optional<Rect> bounds, PreviewStamp)
    {
        if (bounds)
        {
            auto sample = window.inspect({.root = native_canvas->id()});
            if (!sample || sample->nodes.empty())
            {
                return {};
            }
            const auto area   = sample->nodes.front().bounds;
            const auto factor = preview->frame->size.x / area.width;
            *bounds           = {(bounds->x - area.x) * factor, (bounds->y - area.y) * factor, bounds->width * factor,
                                 bounds->height * factor};
        }
        canvas_command({
            {"op",     "outline"                                                          },
            {"bounds", bounds                                                             },
            {"stamp",  preview && preview->frame ? preview->frame->stamp : PreviewStamp {}}
        });
        return {};
    }

    Status Workbench::canvas_visual_state(NodeId node, std::optional<VisualState> state)
    {
        if (!canvas_running())
        {
            canvas_command({
                {"op",    "state"},
                {"node",  node   },
                {"state", state  }
            });
        }
        return {};
    }

    void Workbench::canvas_pick()
    {
        if (!canvas_running() || !preview->frame)
        {
            return;
        }
        const bool pick = !preview->frame->picking;
        canvas_command({
            {"op",    "pick"},
            {"value", pick  }
        });
        if (pick)
        {
            window.focus(structure->id());
        }
        else
        {
            window.focus(native_canvas->id());
        }
    }
} // namespace StudioProject
