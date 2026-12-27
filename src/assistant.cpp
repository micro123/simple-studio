#include "workbench.hpp"
#include "assistant_ipc.hpp"
#include <nlohmann/json.hpp>
#include <libsimple/native_gui/menu.hpp>

namespace StudioProject
{
    using namespace Assistant;
    using namespace StudioUi;
    using namespace std::chrono_literals;
    using Json = nlohmann::json;

    void Workbench::serve_assistant()
    {
        const auto id     = application(root);
        auto       target = app.runtime().main_executor()->post_target();
        assistant         = std::jthread(
            [this, id, target, life = std::weak_ptr(assistant_life)](StopToken stop)
            {
                auto directory = ProcessRuntimeDirectory::open({id, true});
                if (!directory)
                {
                    return;
                }
                auto owner = InterprocessLock::acquire_until(*directory, "owner", SteadyClock::now() + 200ms);
                if (!owner)
                {
                    return;
                }
                IpcEndpointOptions options {id, "workbench", protocol};
                options.limits = {limit, limit * 2, limit * 2, 1};
                auto server    = IpcEndpointServer::create(*directory, *owner, options);
                if (!server)
                {
                    return;
                }
                auto publication = IpcEndpointPublication::publish(*directory, server->descriptor(), *owner);
                if (!publication)
                {
                    return;
                }
                while (!stop.stop_requested())
                {
                    auto stream = server->next_session(SteadyClock::now() + 1s, stop);
                    if (!stream)
                    {
                        continue;
                    }
                    auto channel  = IpcMessageChannel::create(std::move(*stream), limits);
                    auto deadline = SteadyClock::now() + 3s;
                    if (!channel ||
                        !channel->server_handshake({protocol, 1, 1, server->descriptor().endpoint_id}, deadline, stop))
                    {
                        continue;
                    }
                    auto session = IpcRequestSession::create_server(
                        std::move(*channel), target,
                        [this, life](IpcRequestContext request) -> IpcRequestReply
                        {
                            if (life.expired())
                            {
                                return {IpcRequestStatus::Closing};
                            }
                            str  scope(request.payload.begin(), request.payload.end());
                            Json snapshot = {
                                {"connected", true          },
                                {"documents", Json::object()}
                            };
                            for (auto &[key, tab] : tabs)
                            {
                                const auto &file = index.files[key];
                                if (file.image || (!scope.empty() && file.name != scope))
                                {
                                    continue;
                                }
                                auto &doc  = *file.session.document();
                                auto &item = snapshot["documents"][file.name];
                                item       = {
                                    {"revision", doc.revision()},
                                    {"dirty",    doc.dirty()   },
                                    {"text",     doc.text()    }
                                };
                                if (key != active)
                                {
                                    continue;
                                }
                                snapshot["active"]    = file.name;
                                auto       range      = tab.editor->buffer().selection();
                                const auto begin      = take(doc.raw_offset(std::min(range.anchor, range.caret)));
                                const auto end        = take(doc.raw_offset(std::max(range.anchor, range.caret)));
                                snapshot["selection"] = {
                                    {"bytes", {begin, end}},
                                    {"text", doc.text().substr(begin, end - begin)}
                                };
                                if (current_design() && design_node)
                                {
                                    auto        source   = doc.snapshot();
                                    const auto &node     = source->nodes.at(design_node - 1);
                                    snapshot["designer"] = {
                                        {"id",       node.id              },
                                        {"name",     node.name            },
                                        {"type",     node.type            },
                                        {"selected", selected             },
                                        {"layout",   design_status->text()}
                                    };
                                    if (canvas_ready && mounted.contains(design_node))
                                    {
                                        if (auto view = window.preview_layout(mounted.at(design_node)))
                                        {
                                            auto &grid = snapshot["designer"];
                                            for (auto &track : view->columns)
                                            {
                                                grid["columnWidths"].push_back(track.width);
                                            }
                                            for (auto &track : view->rows)
                                            {
                                                grid["rowHeights"].push_back(track.height);
                                            }
                                        }
                                    }
                                    if (attribute_index && *attribute_index < attributes.size())
                                    {
                                        auto &field          = attributes[*attribute_index];
                                        snapshot["property"] = {
                                            {"name",       field.name              },
                                            {"literal",    field.literal           },
                                            {"localCount", field.local             },
                                            {"mixed",      field.mixed             },
                                            {"origin",     attribute_status->text()}
                                        };
                                    }
                                }
                            }
                            auto result = snapshot.dump();
                            if (result.size() >= limit - 1024)
                            {
                                return {IpcRequestStatus::ResourceExhausted};
                            }
                            return {
                                IpcRequestStatus::Success,
                                {result.begin(), result.end()}
                            };
                        });
                    if (session)
                    {
                        (void)session->run_until(deadline, stop);
                    }
                }
            });
    }
} // namespace StudioProject
