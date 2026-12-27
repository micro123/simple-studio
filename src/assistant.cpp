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
                            const auto query = Json::parse(request.payload, nullptr, false);
                            if (!query.is_object() || !query.contains("scope") || !query["scope"].is_string())
                            {
                                return {IpcRequestStatus::InvalidRequest};
                            }
                            const auto scope    = query["scope"].get<str>();
                            Json       snapshot = {
                                {"connected", true          },
                                {"documents", Json::object()}
                            };
                            for (auto &[key, tab] : tabs)
                            {
                                if (!query.contains("inspect") || query["inspect"] != true)
                                {
                                    break;
                                }
                                const auto &file = index.files[key];
                                auto        name = file.name;
                                std::replace(name.begin(), name.end(), '\\', '/');
                                if (file.image || (!scope.empty() && name != scope))
                                {
                                    continue;
                                }
                                auto &doc  = *file.session.document();
                                auto &item = snapshot["documents"][name];
                                item       = {
                                    {"revision", doc.revision()},
                                    {"dirty",    doc.dirty()   },
                                    {"text",     doc.text()    }
                                };
                                if (key != active)
                                {
                                    continue;
                                }
                                snapshot["active"]    = name;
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
                                else if (auto field = source_property())
                                {
                                    snapshot["property"] = {
                                        {"id",         *grid_node                                                               },
                                        {"name",       field->name                                                              },
                                        {"literal",    field->literal                                                           },
                                        {"localCount", field->local                                                             },
                                        {"mixed",      field->mixed                                                             },
                                        {"origin",     field->locked ? "表达式或重复声明" : field->local ? "本地声明" : "未声明"}
                                    };
                                }
                            }
                            if (scope.empty() && query.contains("diagnose") && query["diagnose"] == true)
                            {
                                auto &reports  = snapshot["reports"];
                                auto &problems = reports["problems"] = Json::array();
                                for (const auto &issue : current_issues())
                                {
                                    if (problems.size() == 80)
                                    {
                                        break;
                                    }
                                    problems.push_back({
                                        {"category", issue.category},
                                        {"file",     issue.name    },
                                        {"line",     issue.line    },
                                        {"revision", issue.version },
                                        {"message",  issue.message }
                                    });
                                }
                                auto &build = reports["build"];
                                build       = {
                                    {"workbench",   status->text()        },
                                    {"preview",     preview_status->text()},
                                    {"toolPending", bool(tool_job.task)   }
                                };
                                if (run_session)
                                {
                                    auto &run          = *run_session;
                                    build["candidate"] = {
                                        {"status",   run.status->text()  },
                                        {"versions", run.versions->text()},
                                        {"running",  bool(run.process)   },
                                        {"pending",  bool(run.task)      },
                                        {"semantic", run.semantic->text()},
                                        {"visual",   run.visual->text()  }
                                    };
                                    if (run.process && inspect_snapshot)
                                    {
                                        reports["runtime"] = inspect_snapshot();
                                    }
                                }
                                if (console.output)
                                {
                                    reports["console"] = {
                                        {"paused",     console.paused                 },
                                        {"debugging",  bool(console.process)          },
                                        {"lastOutput", console.output->buffer().text()}
                                    };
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
