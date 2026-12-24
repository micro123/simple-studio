#include "workbench.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <libsimple/core/encoding/utf8.hpp>
#include <fstream>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;

    Workbench::Preview::~Preview()
    {
        timer.cancel();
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
        take(preview_status->set_visibility(Visibility::Visible));
        take(preview_status->set_text(std::move(message)));
        take(stop_preview_button->set_enabled(bool(preview)));
        report = true;
        window.request_redraw();
    }

    void Workbench::stop_preview(str message)
    {
        preview.reset();
        preview_note(std::move(message));
    }

    void Workbench::start_preview(bool alternate)
    {
        using namespace std::chrono_literals;
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        preview.reset();
        if (index.imports_changed)
        {
            preview_note("导入已更改，请先保存并按 F5 重新读取项目");
            return;
        }
        auto            session = std::make_unique<Preview>();
        std::error_code ec;
        auto            dir = fs::temp_directory_path(ec) / ("studio-preview-" + Guid {}.to_string());
        if (ec || !fs::create_directory(dir, ec))
        {
            preview_note("预览失败，无法创建临时目录");
            return;
        }
        session->snapshot = dir;
        // Only project-indexed documents are copied. No save, history or baseline changes.
        for (const auto &file : index.files)
        {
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
        }
        SubProcessOptions options;
        options.executable = preview_host;
        options.arguments  = {"--snapshot", Path {dir.native()}.path(), "--project", Path {root.native()}.path(),
                              "--entry",    index.files.front().name};
        if (alternate)
        {
            options.arguments.push_back("--alternate");
        }
        options.stdin_mode  = SubProcessStreamMode::Null;
        options.stdout_mode = SubProcessStreamMode::Pipe;
        options.hide_window = false;
        if (auto started = session->child.start(std::move(options)); !started)
        {
            preview_note("无法启动预览    " + preview_host.filename() + "    " + started.error().message);
            return;
        }
        session->deadline = SteadyClock::now() + 10s;
        auto &runtime     = app.runtime();
        auto  timer = runtime.scheduler()->schedule_every(100ms, PeriodicPolicy::FixedRateSkip, runtime.main_executor(),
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
        preview_note("正在启动预览    " + index.files.front().name + "    " + preview_host.filename());
    }

    void Workbench::poll_preview()
    {
        auto      &session = *preview;
        const auto exit    = session.child.poll();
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
            if (session.output.size() > 16384)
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
                if (line.starts_with("ERROR "))
                {
                    stop_preview("预览失败    " + line.substr(6) + "    F7 重试");
                    return;
                }
                if (line.starts_with("CONTROL "))
                {
                    session.controls.insert(line.substr(8));
                }
                if (line.starts_with("READY "))
                {
                    // The child has frozen all imports and presented its first frame.
                    session.release_snapshot();
                    session.ready = true;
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
                    if (!session.stale)
                    {
                        preview_note("预览已显示    " + line.substr(6) + "    F7 重启");
                    }
                }
            }
        }
        else if (!bytes && bytes.error().kind != ErrorKind::TimedOut)
        {
            stop_preview("预览通信失败    " + bytes.error().message);
            return;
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
