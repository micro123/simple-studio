#include "workbench.hpp"
#include "profile.hpp"
#include "canvas_protocol.hpp"
#include "canvas_texture.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <libsimple/core/encoding/utf8.hpp>
#include <fstream>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;

    void Workbench::log_preview(str event, nlohmann::json detail)
    {
        if (preview_log_path.empty())
        {
            return;
        }
        detail["event"] = event;
        if (preview)
        {
            detail["elapsed_ms"] =
                std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - preview->started).count();
            detail["pid"]       = preview->child.id();
            detail["page"]      = preview->page;
            detail["component"] = preview->component;
        }
        auto line = detail.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
        preview_log_tail += line;
        if (preview_log_tail.size() > 24576)
        {
            preview_log_tail.erase(0, preview_log_tail.find('\n', preview_log_tail.size() - 16384) + 1);
        }
        std::error_code ec;
        if (fs::exists(preview_log_path, ec) && fs::file_size(preview_log_path, ec) + line.size() > 1024 * 1024)
        {
            return;
        }
        std::ofstream output(preview_log_path, std::ios::app | std::ios::binary);
        output << line;
        if (!output)
        {
            preview_log_error = "预览日志写入失败，请检查状态目录权限";
        }
    }

    void Workbench::show_preview_diagnostics()
    {
        if (!preview_diagnostics)
        {
            preview_diagnostics = add<FormFlyout>(*body, {});
            take(preview_diagnostics->set_title("预览诊断"));
            take(preview_diagnostics->set_automation_id("PreviewDiagnostics"));
            take(preview_diagnostics->set_apply_text("复制并关闭"));
            take(preview_diagnostics->set_cancel_text("关闭"));
            take(preview_diagnostics->set_options(
                {.mode = OverlayMode::Modal, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            take(preview_diagnostics->set_layout({.width = 800, .padding = 20, .max_width = 900, .max_height = 680}));
            take(preview_diagnostics->set_style({.foreground = colors.text,
                                                 .background = colors.surface,
                                                 .border     = colors.border,
                                                 .accent     = colors.focus,
                                                 .font_size  = 14}));
            auto layout = preview_diagnostics->body().layout();
            layout.gap  = 12;
            take(preview_diagnostics->body().set_layout(layout));
            preview_diagnostics_summary = add<TextBlock>(preview_diagnostics->body(), {});
            preview_diagnostics_summary->set_wrap(true);
            take(preview_diagnostics_summary->set_automation_id("PreviewDiagnosticsSummary"));
            take(preview_diagnostics_summary->set_style({.foreground = colors.secondary_text, .font_size = 13}));
            preview_diagnostics_text = add<TextArea>(preview_diagnostics->body(), {.height = 160, .padding = 12});
            take(preview_diagnostics_text->set_style({.foreground   = colors.text,
                                                      .background   = colors.canvas,
                                                      .border       = colors.border,
                                                      .font_size    = 13,
                                                      .border_width = 1}));
            take(preview_diagnostics_text->set_corner_radius(6));
            take(preview_diagnostics_text->set_read_only(true));
            take(preview_diagnostics_text->set_automation_id("PreviewDiagnosticsText"));
            auto *actions = add<Container>(preview_diagnostics->body(), {.gap = 8}, Flow::Row);
            auto *refresh = add<Button>(*actions, {.width = 112, .height = 32, .min_height = 0}, "刷新诊断");
            take(refresh->set_automation_id("RefreshPreviewDiagnostics"));
            take(apply_fluent_button(*refresh, colors));
            auto *restart = add<Button>(*actions, {.width = 128, .height = 32, .min_height = 0}, "重启预览");
            take(restart->set_automation_id("RestartPreview"));
            take(apply_fluent_button(*restart, colors));
            take(links.add(restart->clicked.connect(
                [this]
                {
                    preview_diagnostics->close();
                    pending.push_back(
                        [this]
                        {
                            restart_preview();
                        });
                })));
            take(links.add(refresh->clicked.connect(
                [this]
                {
                    show_preview_diagnostics();
                })));
            take(links.add(preview_diagnostics->submit_requested.connect(
                [this](u64 request)
                {
                    const auto result = app.write_clipboard({.text = preview_diagnostics_report});
                    take(preview_diagnostics->complete(request, result ? "" : result.error().message));
                })));
        }
        str text = "日志：" + preview_log_path.filename().string() + "\n";
        if (preview)
        {
            const Point size {native_canvas->layout().width.value_or(0), native_canvas->layout().height.value_or(0)};
            text += std::format("页面：{}  组件：{}  PID：{}\n阶段：{}  READY：{}\n纹理序号：{}  映射帧：{}  "
                                "画布就绪：{}\n画布尺寸：{} × {}  宿主提交帧：{}\n",
                                preview->page, preview->component, preview->child.id(), preview->phase, preview->ready,
                                preview->texture_serial, preview->mapped_serial, canvas_ready, size.x, size.y,
                                window.submitted_frames());
            const auto &metrics = preview->metrics;
            text += std::format("会话：{}  命令发送：{}  已处理：{}  等待：{}\n"
                                "确认 RTT 最近／峰值：{:.1f} / {:.1f} ms  最老等待：{:.0f} ms\n"
                                "命令写／读：{} / {} B  语义读：{} B  源码写：{} B\n"
                                "处理批次：{}  峰值批量：{}  最近处理：{} µs\n"
                                "源码／已发送／已显示：{} / {} / {}  最近更新：{:.0f} ms\n",
                                preview->texture_id, metrics.sent, metrics.acknowledged.processed,
                                metrics.pending.size(), metrics.recent_ms, metrics.peak_ms,
                                metrics.waiting_ms(SteadyClock::now()), metrics.written, metrics.acknowledged.bytes,
                                metrics.semantic_bytes, metrics.source_bytes, metrics.acknowledged.batches,
                                metrics.acknowledged.max_batch, metrics.acknowledged.elapsed_us, preview->source,
                                preview->sent, preview->displayed, metrics.source_ms);
            text += std::format("RTT 样本：{}  P50 / P95：{:.1f} / {:.1f} ms\n", metrics.samples.size(),
                                metrics.percentile(.5), metrics.percentile(.95));
            text += metrics.waiting_ms(SteadyClock::now()) > 1000 ? "命令等待处理；工作台仍可编辑，必要时手动重启。\n"
                    : preview->source != preview->displayed       ? "更新中，保留上次有效画面。\n"
                                                                  : "静态／已就绪，无新帧正常。\n";
            text += "RTT 包含本机队列和轮询，不等于输入到光子；重启不恢复宿主未声明的业务运行状态。\n";
            text += "静态页面没有新帧是正常的；纹理已接纳和宿主提交不保证像素内容正确。\n";
            text += std::format("缩放：{:.0f}%  偏移：{}, {}  输入连接：{}\n", viewport->zoom() * 100,
                                viewport->scroll().x, viewport->scroll().y, native_canvas->connected());
            if (auto inspected = window.inspect({.max_nodes = 1, .root = native_canvas->id()});
                inspected && !inspected->nodes.empty())
            {
                const auto &node = inspected->nodes.front();
                text +=
                    std::format("画布位置：{}, {}  裁剪：{}, {}, {}, {}  可见策略：{}\n", node.bounds.x, node.bounds.y,
                                node.clip.x, node.clip.y, node.clip.width, node.clip.height, int(node.visibility));
            }
        }
        else
        {
            text += "当前无预览进程，以下为最近一次会话的记录。\n";
            text += "最近状态：" + preview_status->text() + "\n";
        }
        text += preview_log_error;
        preview_diagnostics_report =
            "日志路径：" + preview_log_path.string() + "\n" + text + "\n最近记录：\n" + preview_log_tail;
        take(preview_diagnostics_summary->set_text(text));
        take(preview_diagnostics_text->set_text(preview_log_tail));
        take(preview_diagnostics_text->select({0, 0}));
        take(preview_diagnostics->open_from(*popup_anchor));
    }

    static str launch_profile(StudioProfile::Json config)
    {
        config.erase("resources");
        config.erase("languages");
        return config.dump();
    }

    Workbench::Preview::~Preview()
    {
        timer.cancel();
        if (texture_scope)
        {
            texture_scope->request_stop();
        }
        if (child.started() && child.kill())
        {
            (void)child.wait();
        }
        release_snapshot();
    }

    void Workbench::Preview::release_snapshot()
    {
        if (snapshot.empty())
        {
            return;
        }
        std::error_code ec;
        fs::remove_all(snapshot, ec);
        if (!ec)
        {
            snapshot.clear();
        }
    }

    void Workbench::preview_note(str message)
    {
        log_preview("notice", {
                                  {"message", message}
        });
        take(preview_status->set_visibility(Visibility::Visible));
        take(preview_status->set_text(std::move(message)));
        take(stop_preview_button->set_enabled(preview && (!preview->editing || !*preview->editing)));
        report = true;
        window.request_redraw();
    }

    void Workbench::stop_preview(str message)
    {
        cancel_inline_text();
        cancel_drag();
        canvas_mapping_layout.disconnect();
        log_preview("stopped", {
                                   {"reason", message}
        });
        remember_canvas();
        if (preview && preview->editing)
        {
            take(native_canvas->set_semantics(++preview->semantic_revision, {}));
        }
        preview.reset();
        if (native_canvas)
        {
            native_canvas->set_connected(false);
        }
        canvas_ready = false;
        mounted.clear();
        hit_nodes.clear();
        take(properties->set_enabled(true));
        take(canvas_pick_button->set_enabled(false));
        if (designing)
        {
            take(mount_message->set_text(message + "\n按 F7 重新运行，或点击编辑恢复画布。Studio 草稿已保留。"));
            take(mount_message->set_visibility(Visibility::Visible));
        }
        preview_note(std::move(message));
    }

    Status Workbench::stage_script_snapshot(const fs::path &dir)
    {
        std::error_code ec;
        if (fs::is_regular_file(root / "app.json"))
        {
            auto manifest = nlohmann::json::parse(std::ifstream(root / "app.json"), nullptr, false);
            if (!manifest.is_object())
            {
                return StudioProfile::invalid("应用配置无效");
            }
            std::ofstream(dir / "app.json") << manifest.dump();
            std::set<str> scripts;
            if (manifest.contains("script") && manifest["script"].is_object() && manifest["script"].contains("entry") &&
                manifest["script"]["entry"].is_string())
            {
                scripts.insert(manifest["script"]["entry"].get<str>());
            }
            if (fs::is_regular_file(root / "assets.json"))
            {
                auto assets = nlohmann::json::parse(std::ifstream(root / "assets.json"), nullptr, false);
                if (assets.is_object() && assets.contains("files") && assets["files"].is_array())
                {
                    for (const auto &item : assets["files"])
                    {
                        if (!item.is_object() || !item.contains("source") || !item["source"].is_string())
                        {
                            continue;
                        }
                        auto name = item["source"].get<str>();
                        if (name.ends_with(".lua") || name.ends_with(".py"))
                        {
                            scripts.insert(name);
                        }
                    }
                }
            }
            for (const auto &name : scripts)
            {
                auto source = StudioProfile::local(root, fs::u8path(name));
                if (!source)
                {
                    return std::unexpected(source.error());
                }
                auto target = dir / fs::u8path(name);
                fs::create_directories(target.parent_path(), ec);
                auto current = std::ranges::find(index.files, name, &File::name);
                if (current != index.files.end() && !current->image)
                {
                    std::ofstream stream(target, std::ios::binary);
                    stream << current->session.document()->text();
                    stream.close();
                    if (!stream)
                    {
                        return StudioProfile::invalid("无法生成脚本快照    " + name);
                    }
                }
                else
                {
                    fs::copy_file(fs::u8path(source->path()), target, fs::copy_options::overwrite_existing, ec);
                }
                if (ec)
                {
                    return StudioProfile::invalid("无法生成脚本快照    " + name);
                }
            }
        }
        else
        {
            fs::remove(dir / "app.json", ec);
        }
        return {};
    }

    str Workbench::preview_component(const File &file, bool follow_selection) const
    {
        const auto source = file.session.document()->snapshot();
        if (!source || source->components.empty())
        {
            return {};
        }
        str component = project_path(fs::u8path(file.name).stem());
        if (!std::ranges::contains(source->components, component, &UiSourceComponent::name))
        {
            component = source->components.front().name;
        }
        if (auto cfg = StudioProfile::read(root, fs::u8path(file.name)); cfg && cfg->contains("component"))
        {
            component = cfg->at("component").get<str>();
        }
        if (follow_selection && active)
        {
            const auto selection = tabs.at(*active).editor->buffer().selection();
            const auto at = take(file.session.document()->raw_offset(std::min(selection.anchor, selection.caret)));
            for (const auto &candidate : source->components)
            {
                if (at && candidate.declaration.begin <= at && at < candidate.declaration.end)
                {
                    return candidate.name;
                }
            }
        }
        return component;
    }

    void Workbench::start_preview(bool alternate, bool canvas_state, std::optional<bool> editing)
    {
        cancel_inline_text();
        cancel_drag();
        using namespace std::chrono_literals;
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        // Project-owned wrapper hosts keep their explicit native lifecycle and preview contract.
        if (editing && !settings.host.empty())
        {
            if (*editing)
            {
                preview_note("当前项目使用专属预览宿主，请在 Studio 编辑源码并运行项目预览");
                return;
            }
            editing.reset();
        }
        if (editing && settings.host.empty())
        {
            if (window.statistics().renderer_api == RenderApi::OpenGl)
            {
                preview_note("当前宿主使用 GL，尚不支持共享 GPU 画布；请使用支持 Vulkan 呈现的环境。");
                return;
            }
            if (!designing)
            {
                select_view(true, false);
            }
            if (preview && preview->editing)
            {
                preview->requested_mode = !*editing;
                return;
            }
        }
        canvas_mapping_layout.disconnect();
        if (preview && preview->editing)
        {
            // F10 replaces the embedded session. Its mapped frame must not retarget the new window.
            stop_preview("已切换至独立预览");
        }
        else
        {
            preview.reset();
            native_canvas->set_connected(false);
        }
        if (index.imports_changed)
        {
            preview_note("导入已更改，请先保存并按 F5 重新读取项目");
            return;
        }
        auto            session = std::make_unique<Preview>();
        std::error_code ec;
        auto            runtime_directory = ProcessRuntimeDirectory::open({"studio.preview"});
        if (!runtime_directory)
        {
            preview_note("预览失败，无法创建用户私有运行目录：" + runtime_directory.error().message);
            return;
        }
        auto dir = fs::path(runtime_directory->path().path()) / ("studio-preview-" + Guid {}.to_string());
        if (!fs::create_directory(dir, ec))
        {
            preview_note("预览失败，无法创建临时目录");
            return;
        }
        session->snapshot     = dir;
        session->alternate    = alternate;
        session->canvas_state = canvas_state;
        session->live         = settings.host.empty();
        session->editing      = editing;
        session->page         = editing && *editing && active ? index.files[*active].name : index.files.front().name;
        auto watch            = [&](fs::path file)
        {
            session->watched[file] = fs::last_write_time(file, ec);
        };
        SubProcessOptions options;
        options.arguments = {"--snapshot", Path {dir.native()}.path(),
                             "--project",  Path {root.native()}.path(),
                             "--entry",    session->page};
        if (editing)
        {
            const auto file   = std::ranges::find(index.files, session->page, &File::name);
            const auto source = file->session.document()->snapshot();
            if (source && !source->components.empty())
            {
                session->component = preview_component(*file, *editing);
                options.arguments.insert(options.arguments.end(), {"--component", session->component});
            }
            options.arguments.push_back("--editor");
            session->texture_id    = "sc-" + Guid().to_string().substr(0, 8);
            session->texture_scale = native_canvas->output_scale() * viewport->zoom();
            options.arguments.insert(
                options.arguments.end(),
                {"--canvas", session->texture_id, "--canvas-scale", std::to_string(session->texture_scale)});
            if (window.statistics().renderer_api == RenderApi::Software)
            {
                options.arguments.push_back("--software");
            }
            take(native_canvas->set_source(native_canvas->source() + 1));
            native_canvas->set_connected(true);
            if (!*editing)
            {
                options.arguments.push_back("--run");
            }
            if (!automation_id.empty())
            {
                options.arguments.push_back("--automation");
                options.arguments.push_back(automation_id + "-preview");
            }
        }
        watch(fs::path(preview_host.path()));
        watch(root / fs::path(session->page).replace_extension(".preview.json"));
        if (auto cfg = StudioProfile::read(root, fs::u8path(session->page)))
        {
            session->launch_profile = launch_profile(*cfg);
            if (canvas_state && session->live)
            {
                options.arguments.push_back(preview_dark.value_or(cfg->value("dark", dark)) ? "--dark" : "--light");
                if (preview_language)
                {
                    options.arguments.push_back("--language");
                    options.arguments.push_back(*preview_language);
                }
                if (!sample_mode.empty())
                {
                    options.arguments.push_back("--sample-mode");
                    options.arguments.push_back(sample_mode);
                }
            }
            for (auto key : {"theme", "definitions", "catalog", "font_file"})
            {
                if (cfg->contains(key) && cfg->at(key).is_string())
                {
                    auto file = cfg->at(key).get<fs::path>();
                    if (!StudioProfile::local(root, file))
                    {
                        continue;
                    }
                    watch(root / file);
                    if (str(key) == "theme")
                    {
                        if (auto theme = StudioProfile::read_theme(root, file))
                        {
                            for (const auto &[name, asset] : theme->at("assets").items())
                            {
                                auto rel = asset.get<fs::path>();
                                if (StudioProfile::local(root, rel))
                                {
                                    watch(root / rel);
                                }
                            }
                        }
                    }
                }
            }
        }
        ec.clear();
        const auto logs = Workspace::state_dir() / "preview";
        fs::create_directories(logs, ec);
        preview_log_path = logs / ("preview-" + Guid {}.to_string() + ".jsonl");
        preview_log_tail.clear();
        preview_log_error = ec ? "无法创建预览日志目录" : "";
        log_preview("launch_requested", {
                                            {"page",      session->page     },
                                            {"component", session->component}
        });
        ec.clear();
        // Only project-indexed documents are copied. No save, history or baseline changes.
        for (const auto &file : index.files)
        {
            if (!file.page() || !file.present())
            {
                continue;
            }
            const auto &doc = *file.session.document();
            if (doc.error())
            {
                preview_note("预览失败    " + file.name + "    " + doc.error()->message);
                return;
            }
            const auto path = dir / fs::path(std::u8string(file.name.begin(), file.name.end()));
            fs::create_directories(path.parent_path(), ec);
            std::ofstream stream(path, std::ios::binary);
            stream << doc.text();
            stream.close();
            if (ec || !stream)
            {
                preview_note("无法生成预览快照    " + file.name);
                return;
            }
            session->metrics.source_bytes += doc.text().size();
        }
        if (editing)
        {
            if (auto staged = stage_script_snapshot(dir); !staged)
            {
                preview_note(staged.error().message);
                return;
            }
        }
        options.executable = preview_host;

        if (alternate)
        {
            options.arguments.push_back("--alternate");
        }
        options.stdin_mode  = SubProcessStreamMode::Null;
        options.stdout_mode = SubProcessStreamMode::Pipe;
        options.stderr_mode = SubProcessStreamMode::Pipe;
        options.hide_window = false;
        if (auto started = session->child.start(std::move(options)); !started)
        {
            preview_note("无法启动预览    " + preview_host.filename() + "    " + started.error().message);
            return;
        }
        session->sent     = session->source;
        session->deadline = SteadyClock::now() + 10s;
        auto &runtime     = app.runtime();
        auto  timer = runtime.scheduler()->schedule_every(16ms, PeriodicPolicy::FixedRateSkip, runtime.main_executor(),
                                                          [this]
                                                          {
                                                             poll_preview();
                                                          });
        if (!timer)
        {
            preview_note("无法监视预览    " + timer.error().message);
            return;
        }
        session->timer = std::move(*timer);
        preview        = std::move(session);
        log_preview("started",
                    {
                        {"transport", window.statistics().renderer_api == RenderApi::Software ? "rgba" : "gpu"}
        });
        preview_note("正在启动预览    " + preview->page + "    " + preview_host.filename());
    }

    void Workbench::preview_changed(bool resources)
    {
        if (!preview)
        {
            return;
        }
        auto &s = *preview;
        canvas_mapping_layout.disconnect();
        remember_canvas();
        ++s.source;
        if (s.editing)
        {
            native_canvas->set_connected(false);
            take(native_canvas->set_text_input({}));
            take(native_canvas->set_semantics(++s.semantic_revision, {}));
            s.semantic_texture = 0;
            canvas_ready       = false;
        }
        s.resources_changed |= resources;
        s.stale      = true;
        s.changed_at = SteadyClock::now();
        s.due        = s.changed_at + std::chrono::milliseconds(280);
        preview_note(std::format("源码 v{}    画面 v{}    等待更新", s.source, s.displayed));
    }

    void Workbench::poll_preview()
    {
        using namespace std::chrono_literals;
        if (!preview->failure.empty())
        {
            stop_preview(preview->failure);
            return;
        }
        if (!poll_canvas_texture())
        {
            return;
        }
        auto                &session = *preview;
        std::error_code      ec;
        std::array<u8, 4096> errors;
        for (unsigned batch = 0; batch < 4; ++batch)
        {
            auto bytes = session.child.read_stderr(errors, SteadyClock::now());
            if (!bytes || !*bytes)
            {
                break;
            }
            log_preview("stderr", {
                                      {"text", str(reinterpret_cast<const char *>(errors.data()), *bytes)}
            });
        }
        if (SteadyClock::now() - session.heartbeat >= 5s)
        {
            session.heartbeat = SteadyClock::now();
            log_preview("status", {
                                      {"phase",            session.phase                  },
                                      {"ready",            session.ready                  },
                                      {"texture",          session.texture_serial         },
                                      {"mapped",           session.mapped_serial          },
                                      {"canvas_ready",     canvas_ready                   },
                                      {"host_submitted",   window.submitted_frames()      },
                                      {"source",           session.source                 },
                                      {"displayed",        session.displayed              },
                                      {"sent_commands",    session.metrics.sent           },
                                      {"ack",              session.metrics.acknowledged   },
                                      {"pending_commands", session.metrics.pending.size() },
                                      {"pending_bytes",    session.metrics.pending_bytes  },
                                      {"rtt_ms",           session.metrics.recent_ms      },
                                      {"peak_rtt_ms",      session.metrics.peak_ms        },
                                      {"rtt_samples",      session.metrics.samples.size() },
                                      {"p50_rtt_ms",       session.metrics.percentile(.5) },
                                      {"p95_rtt_ms",       session.metrics.percentile(.95)},
                                      {"command_bytes",    session.metrics.written        },
                                      {"semantic_bytes",   session.metrics.semantic_bytes },
                                      {"source_bytes",     session.metrics.source_bytes   }
            });
        }
        if (session.editing && session.ready)
        {
            const auto scale = native_canvas->output_scale() * viewport->zoom();
            if (scale != session.texture_scale)
            {
                session.texture_scale = scale;
                canvas_command({
                    {"op",    "scale"},
                    {"scale", scale  }
                });
            }
        }
        for (auto &[file, stamp] : session.watched)
        {
            auto next = fs::last_write_time(file, ec);
            if (stamp == next)
            {
                continue;
            }
            stamp = next;
            if (file == fs::path(preview_host.path()) || file.extension() != ".json" ||
                file.filename().string().ends_with(".catalog.json"))
            {
                session.live = false;
            }
            preview_changed(true);
        }
        if (session.ready && session.stale && !session.in_flight && SteadyClock::now() >= session.due)
        {
            session.stale = false;
            auto fail     = [&](const str &why)
            {
                preview_note(std::format("源码 v{}    保留画面 v{}    {}", session.source, session.displayed, why));
            };
            if (index.imports_changed)
            {
                return fail("导入有变化，请保存并按 F5");
            }
            for (auto &file : index.files)
            {
                if (!file.page() || !file.present())
                {
                    continue;
                }
                if (auto error = file.session.document()->error())
                {
                    auto at = ui_error_location(*error);
                    return fail(file.name + (at ? std::format(":{}:{}", at->line, at->column) : str {}) + "    " +
                                error->message);
                }
            }
            if (session.live && session.resources_changed)
            {
                auto cfg = StudioProfile::read(root, fs::u8path(session.page));
                if (!cfg)
                {
                    return fail(cfg.error().message);
                }
                session.live = launch_profile(*cfg) == session.launch_profile;
            }
            if (!session.live)
            {
                return fail("资源或宿主已变化，需要手动重启预览");
            }
            auto next = session.snapshot / "next";
            fs::remove_all(next, ec);
            for (auto &file : index.files)
            {
                if (!file.page() || !file.present())
                {
                    continue;
                }
                auto path = next / fs::u8path(file.name);
                fs::create_directories(path.parent_path(), ec);
                std::ofstream stream(path, std::ios::binary);
                stream << file.session.document()->text();
                session.metrics.source_bytes += file.session.document()->text().size();
                stream.close();
                if (!stream || ec)
                {
                    return fail("无法写入预览快照");
                }
            }
            std::ofstream marker(session.snapshot / "pending");
            marker << session.source << " " << session.resources_changed << "\n";
            marker.close();
            if (!marker)
            {
                return fail("无法发布预览版本");
            }
            fs::rename(session.snapshot / "pending", session.snapshot / "update", ec);
            if (ec)
            {
                return fail(ec.message());
            }
            session.sent              = session.source;
            session.sent_at           = session.changed_at;
            session.sent_resources    = session.resources_changed;
            session.in_flight         = true;
            session.resources_changed = false;
        }
        const auto exit = session.child.poll();
        if (!exit)
        {
            stop_preview("预览状态读取失败    " + exit.error().message);
            return;
        }
        std::array<u8, 4096> buffer;
        auto                 bytes = session.child.read_stdout(buffer, SteadyClock::now());
        if (bytes && *bytes)
        {
            session.output.append(reinterpret_cast<const char *>(buffer.data()), *bytes);
        }
        if (!session.output.empty())
        {
            if (session.output.size() > 65536)
            {
                stop_preview("预览诊断过长，请检查宿主输出");
                return;
            }
            for (auto line_end = session.output.find('\n'); line_end != str::npos; line_end = session.output.find('\n'))
            {
                auto line = session.output.substr(0, line_end);
                session.output.erase(0, line_end + 1);
                if (line.ends_with('\r'))
                {
                    line.pop_back();
                }
                if (!is_valid_utf8(line) || line.contains('\0'))
                {
                    continue;
                }
                if (line.starts_with("ACK ") && session.editing)
                {
                    try
                    {
                        session.metrics.acknowledge(nlohmann::json::parse(line.substr(4)), SteadyClock::now());
                    }
                    catch (const std::exception &error)
                    {
                        stop_preview("预览命令确认失败：" + str(error.what()));
                        return;
                    }
                    continue;
                }
                if (line.starts_with("PHASE "))
                {
                    session.phase = line.substr(6, 160);
                    log_preview("phase", {
                                             {"phase", session.phase}
                    });
                    if (!session.ready)
                    {
                        preview_note("正在启动预览 · " + session.phase + " · " + session.page);
                    }
                    continue;
                }
                if (line.starts_with("ERROR ") || line.starts_with("REJECT ") || line.starts_with("READY ") ||
                    line.starts_with("MODE "))
                {
                    log_preview("protocol", {
                                                {"message", line.substr(0, 2048)}
                    });
                }
                if ((line.starts_with("TEXTURE ") || line.starts_with("PIXELS ")) && session.editing)
                {
                    try
                    {
                        const bool software = line.starts_with("PIXELS ");
                        const auto serial   = std::stoull(line.substr(software ? 7 : 8));
                        if (!software && session.texture_task && session.texture_acknowledging)
                        {
                            if (!poll_canvas_texture())
                            {
                                return;
                            }
                            if (session.texture_task)
                            {
                                session.output.insert(0, line + "\n");
                                break;
                            }
                        }
                        const auto file     = session.snapshot / ("texture-" + std::to_string(serial) + ".json");
                        auto               info     = StudioCanvas::consume(file);
                        Gpu::SharedTexture texture;
                        texture.info = info.at("texture").get<Gpu::SharedTextureInfo>();
                        if (software)
                        {
                            const auto path = session.snapshot / ("pixels-" + std::to_string(serial));
                            auto       data = std::make_shared<std::vector<std::byte>>();
                            {
                                MappedFile mapped(Path {path.native()});
                                const auto bytes = u64(texture.info.width) * texture.info.height * 4;
                                if (!mapped.is_opened() || !texture.info.width || !texture.info.height ||
                                    texture.info.width > 8192 || texture.info.height > 8192 ||
                                    bytes > 64u * 1024 * 1024 || mapped.size() != bytes)
                                {
                                    throw std::runtime_error("软件共享画布尺寸无效");
                                }
                                const auto *start = static_cast<const std::byte *>(mapped.data());
                                data->assign(start, start + mapped.size());
                            }
                            fs::remove(path);
                            for (size_t offset = 0; offset < data->size(); offset += 4)
                            {
                                const auto alpha = std::to_integer<unsigned>((*data)[offset + 3]);
                                for (unsigned channel = 0; channel < 3; ++channel)
                                {
                                    (*data)[offset + channel] = std::byte(
                                        alpha ? std::min(255u,
                                                         (std::to_integer<unsigned>((*data)[offset + channel]) * 255 +
                                                          alpha / 2) /
                                                             alpha)
                                              : 0);
                                }
                            }
                            if (info.at("version").get<u64>() != session.source)
                            {
                                continue;
                            }
                            take(native_canvas->set_frame(native_canvas->source(), serial,
                                                          {data, *data, texture.info.width, texture.info.height, 0, 0,
                                                           size_t(texture.info.width) * 4},
                                                          info.at("size").get<Point>()));
                        }
                        else
                        {
                            if (session.texture_task && session.texture_task->state() != TaskState::Pending &&
                                session.texture_task->state() != TaskState::Running)
                            {
                                if (!poll_canvas_texture())
                                {
                                    return;
                                }
                            }
                            if (session.texture_task)
                            {
                                throw std::runtime_error("GPU 画布出现重复在途纹理");
                            }
                            if (!session.texture_scope)
                            {
                                session.texture_scope = take(TaskScope::create(app.runtime().task_environment()));
                            }
                            session.pending_texture      = serial;
                            session.pending_texture_info = std::move(info);
                            session.texture_task         = take(session.texture_scope->submit(
                                [id = session.texture_id, stream = std::move(session.texture_stream),
                                 texture = std::move(texture)](TaskContext &ctx) mutable -> Result<Preview::Transfer>
                                {
                                    if (!stream.open())
                                    {
                                        stream = StudioCanvas::connect_texture(id, ctx.stop.stop_token());
                                    }
                                    auto memory = stream.read_handle(SteadyClock::now() + 2s, ctx.stop.stop_token());
                                    if (!memory)
                                    {
                                        return std::unexpected(memory.error());
                                    }
                                    texture.memory = std::move(*memory);
                                    return Preview::Transfer {std::move(stream), std::move(texture), false};
                                }));
                            continue;
                        }
                        session.texture_info = info;
                        accept_canvas_texture(serial, info);
                    }
                    catch (const std::exception &error)
                    {
                        auto ended = session.child.poll();
                        if (ended && *ended && !(*ended)->succeeded())
                        {
                            stop_preview(std::format("预览进程异常退出（{}），按 F7 重试", (*ended)->exit_code));
                        }
                        else
                        {
                            stop_preview("GPU 画布接入失败：" + str(error.what()));
                        }
                        return;
                    }
                    continue;
                }
                if (line.starts_with("CLIPBOARD ") && session.editing)
                {
                    auto text = nlohmann::json::parse(line.substr(10)).get<str>();
                    if (auto written = app.write_clipboard({.text = std::move(text)}); !written)
                    {
                        preview_note("画布剪贴板写入失败：" + written.error().message);
                    }
                    continue;
                }
                if (line.starts_with("VALIDATED ") && session.editing)
                {
                    canvas_validated(std::stoull(line.substr(10)));
                    continue;
                }
                if (line.starts_with("FRAME ") && session.editing)
                {
                    canvas_frame(std::stoull(line.substr(6)));
                    continue;
                }
                if (line.starts_with("INPUT ") && session.editing)
                {
                    auto input = nlohmann::json::parse(line.substr(6)).get<PreviewInput>();
                    auto local = window.inspect({.root = native_canvas->id()});
                    if (input.event.kind == InputEvent::Kind::Up)
                    {
                        log_preview("drag_release",
                                    {
                                        {"layout",         local && !local->nodes.empty() && local->nodes.front().has_layout},
                                        {"frame",          input.stamp.frame                                                },
                                        {"accepted_frame", session.frame ? session.frame->stamp.frame : 0                   },
                                        {"x",              input.event.position.x                                           },
                                        {"y",              input.event.position.y                                           }
                        });
                    }
                    if (local && !local->nodes.empty() && session.frame && input.stamp == session.frame->stamp)
                    {
                        const auto bounds    = local->nodes.front().bounds;
                        const auto factor    = bounds.width / session.frame->size.x;
                        input.event.position = {bounds.x + input.event.position.x * factor,
                                                bounds.y + input.event.position.y * factor};
                        input.event.delta.x *= factor;
                        input.event.delta.y *= factor;
                        input.event.root_position = input.event.position;
                        input.stamp               = canvas_stamp();
                        if (canvas_running())
                        {
                            if (input.event.kind == InputEvent::Kind::Down)
                            {
                                auto node = hit_nodes.find(input.hit);
                                if (node != hit_nodes.end())
                                {
                                    pick_design(node->second, false);
                                }
                                else if (const auto *remote = canvas_node(input.hit))
                                {
                                    const auto &origin = remote->view.origin;
                                    auto        file = std::ranges::find(index.files, origin.source.file, &File::name);
                                    if (file != index.files.end())
                                    {
                                        auto source = file->session.document()->snapshot();
                                        if (source && source->digest == origin.source_digest)
                                        {
                                            auto declaration = std::ranges::find(source->nodes, origin.source_begin,
                                                                                 [](const auto &part)
                                                                                 {
                                                                                     return part.declaration.begin;
                                                                                 });
                                            if (declaration != source->nodes.end() && !declaration->dynamic &&
                                                declaration->declaration.end == origin.source_end)
                                            {
                                                open(size_t(file - index.files.begin()), declaration->type_range,
                                                     false);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        else
                        {
                            pointer(input);
                        }
                    }
                    continue;
                }
                if (line.starts_with("ACTION ") && session.editing)
                {
                    const auto action = line.substr(7);
                    if (action == "save")
                    {
                        publish();
                    }
                    else if (action == "focus-next")
                    {
                        native_canvas->traverse();
                    }
                    else if (action == "run")
                    {
                        start_preview(false, true, false);
                    }
                    else if (action == "stop")
                    {
                        start_preview(false, true, true);
                    }
                    else if (active && (action == "undo" || action == "redo"))
                    {
                        auto &document = *index.files[*active].session.document();
                        if (action == "undo" && document.can_undo())
                        {
                            take(tabs.at(*active).editor->undo());
                        }
                        if (action == "redo" && document.can_redo())
                        {
                            take(tabs.at(*active).editor->redo());
                        }
                    }
                    continue;
                }
                if (line.starts_with("NOTE "))
                {
                    preview_note(line.substr(5));
                    continue;
                }
                if (line.starts_with("MODE ") && session.editing)
                {
                    session.editing = line.substr(5) == "edit";
                    preview_note(*session.editing ? "编辑模式 · 属性与结构创作" : "运行模式 · 调整属性后 Ctrl+S 保存");
                    cancel_drag();
                    if (canvas_running())
                    {
                        window.focus(native_canvas->id());
                    }
                    else
                    {
                        window.focus(structure->id());
                    }
                    if (current_design() && design_node)
                    {
                        decorate();
                    }
                    continue;
                }
                if (session.in_flight && (line.starts_with("SHOWN ") || line.starts_with("REJECT ")))
                {
                    session.in_flight = false;
                    if (line.starts_with("SHOWN "))
                    {
                        session.shown_message = line.substr(6);
                        if (!session.editing)
                        {
                            session.displayed = session.sent;
                        }
                    }
                    else
                    {
                        session.resources_changed |= session.sent_resources;
                    }
                    preview_note(std::format(
                        "源码 v{}    画面 v{}    {}    {} ms", session.source, session.displayed,
                        line.starts_with("SHOWN ") && session.editing && !canvas_ready
                            ? "更新中，保留上次有效画面"
                            : line.substr(line.find(' ') + 1),
                        std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - session.sent_at)
                            .count()));
                }
                if (line.starts_with("ERROR "))
                {
                    stop_preview("预览失败    " + line.substr(6) + "    F7 重试");
                    return;
                }
                if (line.starts_with("CONTROL "))
                {
                    session.controls.insert(line.substr(8));
                }
                if (!line.starts_with("CONTROL ") && !line.starts_with("READY ") && !line.starts_with("SHOWN ") &&
                    !line.starts_with("REJECT "))
                {
                    log_preview("stdout", {
                                              {"text", line.substr(0, 2048)}
                    });
                }
                if (line.starts_with("READY "))
                {
                    // The child has frozen all imports and presented its first frame.
                    if (!session.editing)
                    {
                        session.displayed = 1;
                    }
                    session.ready     = true;
                    if (index.project_controls != session.controls)
                    {
                        index.project_controls = std::move(session.controls);
                        index.rebuild();
                        refresh_files();
                        if (active)
                        {
                            outline_for(*active);
                        }
                    }
                    if (!session.stale && (!session.editing || canvas_ready))
                    {
                        preview_note("预览已显示    " + line.substr(6) + "    画面 v1");
                    }
                }
            }
        }
        else if (!bytes && bytes.error().kind != ErrorKind::TimedOut)
        {
            stop_preview("预览通信失败    " + bytes.error().message);
            return;
        }
        if (!*exit && session.requested_mode && session.ready && !session.stale && !session.in_flight && !session.edit)
        {
            const bool run = *session.requested_mode;
            session.requested_mode.reset();
            if (run)
            {
                if (auto staged = stage_script_snapshot(session.snapshot); !staged)
                {
                    preview_note(staged.error().message);
                    return;
                }
            }
            canvas_command({
                {"op",      "mode"},
                {"running", run   }
            });
        }
        if (*exit && (!bytes || !*bytes))
        {
            if ((*exit)->succeeded() && session.ready)
            {
                stop_preview("预览窗口已关闭");
            }
            else
            {
                stop_preview(std::format("预览进程异常退出（{}），按 F7 重试", (*exit)->exit_code));
            }
        }
        else if (!session.ready && SteadyClock::now() >= session.deadline)
        {
            stop_preview("预览启动超时，按 F7 重试");
        }
    }

} // namespace StudioProject
