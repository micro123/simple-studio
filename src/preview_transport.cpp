#include "workbench.hpp"
#include "canvas_protocol.hpp"
#include "canvas_texture.hpp"

namespace StudioProject
{
    using namespace StudioUi;
    using namespace std::chrono_literals;

    void Workbench::accept_canvas_texture(u64 serial, const nlohmann::json &info)
    {
        auto &session           = *preview;
        session.texture_info    = info;
        session.texture_version = info.at("version").get<u64>();
        if (session.texture_version > session.source)
        {
            throw std::runtime_error("画布纹理版本超过当前草稿");
        }
        if (!session.texture_serial)
        {
            log_preview("first_texture_accepted", {
                                                      {"serial",    serial                 },
                                                      {"version",   session.texture_version},
                                                      {"transport", "gpu"                  }
            });
        }
        session.texture_serial = serial;
        session.phase          = "texture-accepted";
        const auto size        = info.at("size").get<Point>();
        const auto layout      = native_canvas->layout();
        if (canvas_ready && session.frame && session.texture_version == session.source &&
            session.frame->version == session.source && session.frame->stamp.frame == session.mapped_serial &&
            session.frame->size == size && layout.width == size.x && layout.height == size.y)
        {
            update_canvas_semantics();
        }
        else
        {
            map_canvas();
        }
        confirm_canvas_version();
    }

    void Workbench::update_canvas_semantics()
    {
        if (preview->semantic_texture != preview->texture_serial)
        {
            take(native_canvas->set_text_input(preview->texture_info.at("caret").get<std::optional<Rect>>()));
            take(native_canvas->set_semantics(
                ++preview->semantic_revision,
                preview->texture_info.at("semantics").get<std::vector<ExternalSemanticNode>>()));
            preview->semantic_texture = preview->texture_serial;
        }
    }

    void Workbench::confirm_canvas_version()
    {
        if (!preview || !canvas_ready || preview->texture_version != preview->source ||
            preview->displayed == preview->texture_version)
        {
            return;
        }
        auto &session     = *preview;
        session.displayed = session.texture_version;
        session.metrics.source_ms =
            session.changed_at == SteadyTimePoint {}
                ? 0
                : std::chrono::duration<double, std::milli>(SteadyClock::now() - session.changed_at).count();
        preview_note(session.source == 1 ? std::format("预览已显示    {}    画面 v1", session.component)
                                         : std::format("源码 v{}    画面 v{}    已显示    {:.0f} ms", session.source,
                                                       session.displayed, session.metrics.source_ms));
    }

    bool Workbench::poll_canvas_texture()
    {
        auto &session = *preview;
        if (!session.texture_task)
        {
            return true;
        }
        const auto state = session.texture_task->state();
        if (state == TaskState::Pending || state == TaskState::Running)
        {
            return true;
        }
        auto result = session.texture_task->take_result();
        session.texture_task.reset();
        if (!result)
        {
            stop_preview("GPU 画布传输失败：" + result.error().message + "；草稿已保留，请重启");
            return false;
        }
        if (result->acknowledged)
        {
            session.texture_stream        = std::move(result->stream);
            session.pending_texture       = 0;
            session.texture_acknowledging = false;
            return true;
        }
        try
        {
            const auto version = session.pending_texture_info.at("version").get<u64>();
            if (version > session.source)
            {
                throw std::runtime_error("画布纹理版本超过当前草稿");
            }
            if (version == session.source)
            {
                take(import_canvas_texture(window, *native_canvas, native_canvas->source(), session.pending_texture,
                                           result->texture, session.pending_texture_info.at("size").get<Point>()));
                accept_canvas_texture(session.pending_texture, session.pending_texture_info);
            }
            session.texture_acknowledging = true;
            session.texture_task          = take(session.texture_scope->submit(
                [transfer = std::move(*result)](TaskContext &ctx) mutable -> Result<Preview::Transfer>
                {
                    const u8 accepted = 1;
                    auto     sent =
                        transfer.stream.write_some({&accepted, 1}, SteadyClock::now() + 2s, ctx.stop.stop_token());
                    if (!sent)
                    {
                        return std::unexpected(sent.error());
                    }
                    if (*sent != 1)
                    {
                        return std::unexpected(Error {ErrorKind::Io, "studio.canvas", 0, "GPU 画布确认未发送"});
                    }
                    transfer.acknowledged = true;
                    return std::move(transfer);
                }));
        }
        catch (const std::exception &error)
        {
            stop_preview("GPU 画布接入失败：" + str(error.what()));
            return false;
        }
        return true;
    }

    void Workbench::restart_preview()
    {
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        remember_canvas();
        const auto alternate    = preview && preview->alternate;
        const auto canvas_state = preview ? preview->canvas_state : true;
        const auto editing      = preview ? preview->editing : std::optional<bool> {true};
        stop_preview("正在手动重启预览，草稿已保留");
        restore_canvas = true;
        start_preview(alternate, canvas_state, editing);
    }
} // namespace StudioProject
