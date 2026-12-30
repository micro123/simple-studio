#include "workbench.hpp"
#include "assistant_ipc.hpp"
#include "canvas_protocol.hpp"
#include "artboards.hpp"
#include <libsimple/native_gui/layout_analysis.hpp>
#include <nlohmann/json.hpp>
#include <libsimple/native_gui/menu.hpp>
#include <libsimple/image/png.hpp>
#include <libsimple/image/image_processing.hpp>
#include <cmath>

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
                            const auto scope = query["scope"].get<str>();
                            if (query.contains("candidate") && !query["candidate"].empty())
                            {
                                const auto text = candidate_request(query["candidate"], scope).dump();
                                return {
                                    IpcRequestStatus::Success,
                                    {text.begin(), text.end()}
                                };
                            }
                            if (query.value("refresh_files", false))
                            {
                                refresh_files();
                            }
                            const auto capture = query.value("capture", "");
                            if (!capture.empty())
                            {
                                auto respond = [](Json value) -> IpcRequestReply
                                {
                                    auto text = value.dump();
                                    return {
                                        IpcRequestStatus::Success,
                                        {text.begin(), text.end()}
                                    };
                                };
                                if (window.has_overlay())
                                {
                                    if (assistant_capture)
                                    {
                                        (void)window.cancel_screenshot(assistant_capture->request);
                                        assistant_capture.reset();
                                    }
                                    return respond({
                                        {"error", "请先关闭浮层或将浮动面板回停靠，再采集画布"}
                                    });
                                }
                                if (!current_design() || !canvas_ready || !native_canvas || !native_canvas->visible() ||
                                    !preview || !preview->editing || !preview->ready || preview->stale ||
                                    !preview->frame || (!scope.empty() && scope != index.files[*active].name))
                                {
                                    if (assistant_capture)
                                    {
                                        (void)window.cancel_screenshot(assistant_capture->request);
                                        assistant_capture.reset();
                                    }
                                    return respond({
                                        {"error", "请打开当前页面的设计画布并等待预览就绪"}
                                    });
                                }
                                auto layout = window.inspect({.root = native_canvas->id()});
                                if (!layout || layout->nodes.empty() || !layout->nodes.front().has_layout)
                                {
                                    return respond({
                                        {"error", "画布还没有可用布局"}
                                    });
                                }
                                const auto &node = layout->nodes.front();
                                const float x    = std::max(node.bounds.x, node.clip.x);
                                const float y    = std::max(node.bounds.y, node.clip.y);
                                Rect        bounds {
                                    x, y,
                                    std::max(
                                        0.f,
                                        std::min(node.bounds.x + node.bounds.width, node.clip.x + node.clip.width) - x),
                                    std::max(
                                        0.f,
                                        std::min(node.bounds.y + node.bounds.height, node.clip.y + node.clip.height) -
                                            y)};
                                if (visual_region)
                                {
                                    const auto &region = *visual_region;
                                    if (region.file != index.files[*active].name ||
                                        region.revision != index.files[*active].session.document()->revision())
                                    {
                                        return respond({
                                            {"error", "视觉检查范围已过期，请重新框选或清除范围"}
                                        });
                                    }
                                    const auto scale = node.bounds.width / preview->frame->size.x;
                                    const Rect r {node.bounds.x + region.bounds.x * scale,
                                                  node.bounds.y + region.bounds.y * scale, region.bounds.width * scale,
                                                  region.bounds.height * scale};
                                    const auto left = std::max(bounds.x, r.x), top = std::max(bounds.y, r.y);
                                    bounds = {left, top,
                                              std::max(0.f, std::min(bounds.x + bounds.width, r.x + r.width) - left),
                                              std::max(0.f, std::min(bounds.y + bounds.height, r.y + r.height) - top)};
                                }
                                auto      &doc      = *index.files[*active].session.document();
                                auto       source   = doc.snapshot();
                                const bool matching = std::ranges::all_of(
                                    preview->frame->sources,
                                    [this](const auto &entry)
                                    {
                                        const auto file = std::ranges::find(index.files, entry.first, &File::name);
                                        return file != index.files.end() && file->session.document()->snapshot() &&
                                               file->session.document()->snapshot()->digest == entry.second;
                                    });
                                if (!matching || !source ||
                                    !preview->frame->sources.contains(index.files[*active].name) ||
                                    preview->frame->sources.at(index.files[*active].name) != source->digest)
                                {
                                    if (assistant_capture)
                                    {
                                        (void)window.cancel_screenshot(assistant_capture->request);
                                        assistant_capture.reset();
                                    }
                                    return respond({
                                        {"error", "预览与当前源码尚未同步，请等待刷新后重试"}
                                    });
                                }
                                if (capture == "begin")
                                {
                                    if (assistant_capture)
                                    {
                                        (void)window.cancel_screenshot(assistant_capture->request);
                                        assistant_capture.reset();
                                    }
                                    auto shot = window.request_screenshot();
                                    if (!shot)
                                    {
                                        return respond({
                                            {"error", "当前无法请求画布截图，请稍后重试"}
                                        });
                                    }
                                    auto token = std::to_string(shot->scene) + ":" + std::to_string(shot->sequence);
                                    assistant_capture = AssistantCapture {
                                        *shot, *active, doc.revision(), bounds, preview->frame->sources, token};
                                    return respond({
                                        {"capture", token}
                                    });
                                }
                                if (!assistant_capture || assistant_capture->token != capture)
                                {
                                    return respond({
                                        {"error", "截图请求已失效，请重新采集"}
                                    });
                                }
                                auto &pending = *assistant_capture;
                                if (pending.file != *active || pending.revision != doc.revision() ||
                                    pending.sources != preview->frame->sources || pending.bounds.x != bounds.x ||
                                    pending.bounds.y != bounds.y || pending.bounds.width != bounds.width ||
                                    pending.bounds.height != bounds.height)
                                {
                                    (void)window.cancel_screenshot(pending.request);
                                    assistant_capture.reset();
                                    return respond({
                                        {"error", "页面、源码或画布布局已改变，请重新采集"}
                                    });
                                }
                                auto shot = window.take_screenshot(pending.request);
                                if (!shot)
                                {
                                    assistant_capture.reset();
                                    return respond({
                                        {"error", "画布截图失败，请重新采集"}
                                    });
                                }
                                if (!*shot)
                                {
                                    return respond({
                                        {"pending", true}
                                    });
                                }
                                assistant_capture.reset();
                                const auto &frame  = **shot;
                                const auto &pixels = frame.pixels;
                                const auto  left =
                                    std::clamp(int(std::ceil(bounds.x * frame.scale)), 0, int(pixels.width));
                                const auto top =
                                    std::clamp(int(std::ceil(bounds.y * frame.scale)), 0, int(pixels.height));
                                const auto right = std::clamp(int(std::floor((bounds.x + bounds.width) * frame.scale)),
                                                              left,
                                                              int(pixels.width));
                                const auto bottom =
                                    std::clamp(int(std::floor((bounds.y + bounds.height) * frame.scale)),
                                               top,
                                               int(pixels.height));
                                if (right == left || bottom == top)
                                {
                                    return respond({
                                        {"error", "画布不在窗口可见范围内"}
                                    });
                                }
                                auto owner = std::make_shared<Platform::Image>(std::move((**shot).pixels));
                                // Studio's opaque main target has straight and premultiplied RGBA in common.
                                Simple::Image::Frame image {owner, owner->pixels, owner->width, owner->height, 0,
                                                            0,     owner->stride};
                                const auto factor = std::min(1.f, 1600.f / std::max(right - left, bottom - top));
                                Simple::Image::ProcessingOptions options;
                                options.crop   = Simple::Image::PixelRect {u32(left), u32(top), u32(right - left),
                                                                           u32(bottom - top)};
                                options.width  = std::max(1U, u32((right - left) * factor));
                                options.height = std::max(1U, u32((bottom - top) * factor));
                                auto crop      = Simple::Image::process(image, options);
                                if (!crop)
                                {
                                    return respond({
                                        {"error", "画布裁剪失败"}
                                    });
                                }
                                auto png = Simple::Image::encode_png(crop->pixels, crop->width, crop->height);
                                if (!png || png->size() > 1400 * 1024)
                                {
                                    return respond({
                                        {"error", "画布图片过大或无法编码，请缩小画布后重试"}
                                    });
                                }
                                auto encoded = Crypto::base64_encode(*png);
                                if (!encoded)
                                {
                                    return respond({
                                        {"error", "画布图片编码失败"}
                                    });
                                }
                                auto name = index.files[*active].name + " · 编辑版本 " +
                                            std::to_string(doc.revision()) + " · 预览版本 " +
                                            std::to_string(preview->frame->stamp.revision) + " · 宿主帧 " +
                                            std::to_string(frame.frame.submitted) + " · 可见画布";
                                return respond({
                                    {"image", {{"name", name}, {"data_url", "data:image/png;base64," + *encoded}}}
                                });
                            }
                            Json snapshot = {
                                {"connected", true          },
                                {"documents", Json::object()}
                            };
                            if (visual_region)
                            {
                                const auto &region       = *visual_region;
                                const auto  file         = std::ranges::find(index.files, region.file, &File::name);
                                snapshot["visual_check"] = {
                                    {"file",     region.file                                                                                              },
                                    {"revision", region.revision                                                                                          },
                                    {"begin",    region.source.begin                                                                                      },
                                    {"end",      region.source.end                                                                                        },
                                    {"current",  file != index.files.end() &&
                                                    file->session.document()->revision() == region.revision},
                                    {"images",   "仅用户本轮显式附带的截图会发送；模型结论不是本地实测"                                                   }
                                };
                                auto evidence = canvas_sample();
                                if (evidence)
                                {
                                    const auto report    = analyze_layout(*evidence);
                                    auto      &check     = snapshot["visual_check"];
                                    check["partial"]     = report.partial;
                                    check["local_rules"] = Json::array();
                                    for (const auto &issue : report.issues)
                                    {
                                        const auto node =
                                            std::ranges::find(evidence->nodes, issue.node, &DiagnosticNode::id);
                                        if (node != evidence->nodes.end() && node->origin.source.file == region.file &&
                                            node->origin.source_begin >= region.source.begin &&
                                            node->origin.source_end <= region.source.end)
                                        {
                                            check["local_rules"].push_back({
                                                {"kind",   int(issue.kind)},
                                                {"detail", issue.detail   }
                                            });
                                        }
                                    }
                                }
                                if (artboards && artboards->current)
                                {
                                    for (const auto &board : artboards->current->boards)
                                    {
                                        snapshot["visual_check"]["scenes"].push_back({
                                            {"name",         board.spec.name             },
                                            {"error",        board.error                 },
                                            {"local_issues", board.analysis.issues.size()},
                                            {"current",      artboard_current()          }
                                        });
                                    }
                                }
                            }
                            for (size_t key = 0; key < index.files.size(); ++key)
                            {
                                if (!query.contains("inspect") || query["inspect"] != true)
                                {
                                    break;
                                }
                                const auto &file = index.files[key];
                                const auto &name = file.name;
                                if ((!file.page() && !tabs.contains(key)) || file.image || !file.present() ||
                                    (!scope.empty() && name != scope))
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
                                if (key != active || !tabs.contains(key))
                                {
                                    continue;
                                }
                                snapshot["active"]    = name;
                                auto       range      = tabs.at(key).editor->buffer().selection();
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
