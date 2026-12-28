#include "assistant_panel.hpp"
#include "workbench.hpp"
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

namespace StudioProject
{
    using namespace std::chrono_literals;

#ifndef STUDIO_ASSISTANT_WEBVIEW2
    Result<CefEngine *> AssistantRuntime::engine(bool wayland)
    {
        if (!engine_)
        {
            const char *directory = std::getenv("STUDIO_CEF_RUNTIME");
            const char *sandbox   = std::getenv("STUDIO_CEF_DISABLE_SANDBOX");
            auto        created   = CefEngine::create(
                argc_,
                argv_,
                {.resources_directory = directory ? std::filesystem::absolute(directory).string()
                                                  : (take(current_module_path()).parent() / "cef-runtime").path(),
                 .disable_sandbox     = sandbox && std::string_view(sandbox) == std::string_view("1"),
                 .wayland             = wayland});
            if (!created)
            {
                std::cerr << "Studio CEF: " << created.error().describe() << "\n";
                return std::unexpected(created.error());
            }
            engine_ = std::move(*created);
        }
        return engine_.get();
    }

    void AssistantRuntime::pump()
    {
        if (engine_)
        {
            engine_->pump();
        }
    }

    Status AssistantRuntime::shutdown()
    {
        if (engine_)
        {
            return engine_->shutdown();
        }
        return {};
    }
#endif

    void AssistantPanel::close_browser()
    {
#ifdef STUDIO_ASSISTANT_WEBVIEW2
        browser_->close();
#else
        browser_->close(true);
#endif
    }

    AssistantPanel::AssistantPanel(Application      &app,
                                   Window           &window,
                                   DockWorkspace    &workspace,
                                   AssistantRuntime &runtime,
                                   std::function<void()>
                                       open_request,
                                   std::function<void()>
                                       configure,
                                   std::function<void()>
                                       restart)
        : app_(app), window_(window), workspace_(workspace), runtime_(runtime), open_request_(std::move(open_request))
    {
        auto pane = std::make_unique<DockItem>();
        take(pane->set_key("assistant"));
        take(pane->set_header("Studio 助手"));
        take(pane->set_minimum({300, 240}));
        auto *body = add<Container>(*pane, {.gap = 0}, Flow::Grid);
        take(body->set_grid_columns({GridTrack::star()}));
        take(body->set_grid_rows({GridTrack::pixels(40), GridTrack::star()}));
        auto *tools    = add<Container>(*body,
                                        {
                                            .padding = {8, 4},
                                            .gap     = 6
        },
                                        Flow::Row);
        auto *settings = add<Button>(*tools,
                                     {
                                         .height     = 30,
                                         .min_height = 0,
                                         .padding    = {10, 2}
        },
                                     "供应商设置");
        take(settings->set_automation_id("AssistantSettings"));
        auto *reload = add<Button>(*tools,
                                   {
                                       .height     = 30,
                                       .min_height = 0,
                                       .padding    = {10, 2}
        },
                                   "重启助手");
        take(reload->set_automation_id("RestartAssistant"));
        configure_link_ = take(settings->clicked.connect(std::move(configure)));
        restart_link_   = take(reload->clicked.connect(std::move(restart)));
        placeholder_    = add<Container>(*body,
                                         {.padding              = 16,
                                          .gap                  = 12,
                                          .horizontal_alignment = Alignment::Center,
                                          .vertical_alignment   = Alignment::Center,
                                          .row                  = 1},
                                         Flow::Column);
        status_         = add<TextBlock>(*placeholder_, {.max_width = 320, .horizontal_alignment = Alignment::Center},
                                         "打开助手以开始对话");
        status_->set_center_ink(true);
        retry_ = add<Button>(*placeholder_, {.width = 128, .height = 34, .horizontal_alignment = Alignment::Center},
                             "打开助手");
        auto caption = std::make_unique<TextBlock>(retry_->text());
        caption->set_center_ink(true);
        take(caption->set_layout({.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
        take(caption->set_hit_test_visible(false));
        retry_text_ = caption.get();
        take(retry_->set_content(std::move(caption)));
#ifdef STUDIO_ASSISTANT_WEBVIEW2
        view_ = add<NativeViewHost>(*body, {.row = 1});
#else
        view_ = add<ExternalView>(*body, {.row = 1});
#endif
        take(view_->set_visibility(Visibility::Hidden));
        take(workspace_.register_item(std::move(pane)));
        take(workspace_.move("main", {"assistant"}, "main", {.group = "fields"}, workspace_.revision()));
        take(workspace_.hide("main", {"assistant"}));
        take(view_->set_automation_id("StudioAssistantWeb"));
        retry_link_ = take(retry_->clicked.connect(
            [this]
            {
                if (options_)
                {
                    this->restart();
                }
                else
                {
                    open_request_();
                }
            }));
    }

    AssistantPanel::~AssistantPanel()
    {
        if (browser_)
        {
            close_browser();
            // The control and Application are still alive while CEF releases its borrow.
            while (!browser_->state().closed)
            {
                runtime_.pump();
                std::this_thread::sleep_for(1ms);
            }
            browser_.reset();
        }
        if (process_)
        {
            process_->close_stdin();
            (void)process_->wait_until(SteadyClock::now() + 2s);
        }
    }

    void AssistantPanel::focus()
    {
        if (workspace_.snapshot()->hidden.contains("assistant"))
        {
            take(workspace_.show("assistant"));
        }
        if (auto state = workspace_.snapshot())
        {
            for (const auto &host : state->hosts)
            {
                if (auto *layout = workspace_.layout(host.id); layout && layout->item("assistant"))
                {
                    take(layout->select("assistant"));
                }
            }
        }
        // Studio currently uses Overlay floating hosts, all within the main Window.
        focus_pending_ = true;
    }

    void AssistantPanel::open(SubProcessOptions options)
    {
        options_ = std::move(options);
        focus();
        if (closing_ || service_restart_)
        {
            return;
        }
        if (starting_)
        {
            context_pending_ = true;
            return;
        }
        if (process_)
        {
            auto exited = process_->poll();
            if (exited && *exited)
            {
                process_.reset();
            }
        }
        if (process_ && browser_ && !browser_->state().closed)
        {
            // The existing service accepts context via its authenticated instance marker.
            refresh_     = std::make_unique<SubProcess>();
            auto refresh = *options_;
            refresh.environment.emplace_back("STUDIO_ASSISTANT_EMBEDDED", "1");
            refresh.stdout_mode = SubProcessStreamMode::Null;
            if (!refresh_->start(std::move(refresh)))
            {
                fail("无法更新助手上下文，请重试");
            }
            return;
        }
        start();
    }

    void AssistantPanel::start()
    {
        if (!options_ || closing_ || starting_)
        {
            return;
        }
        if (browser_ && !browser_->state().closed)
        {
            close_browser();
            // Restart is completed at an ordinary checkpoint after OnBeforeClose.
            restart_pending_ = true;
            return;
        }
        browser_.reset();
        process_.reset();
        pending_url_.clear();
        take(view_->set_visibility(Visibility::Hidden));
        take(status_->set_text("正在连接本地助手…"));
        take(placeholder_->set_visibility(Visibility::Visible));
        take(status_->set_visibility(Visibility::Visible));
        take(retry_->set_visibility(Visibility::Collapsed));
        take(app_.set_checkpoint_interval(16ms));
        auto options = *options_;
        options.environment.emplace_back("STUDIO_ASSISTANT_EMBEDDED", "1");
        options.environment.emplace_back("STUDIO_AGENT_OWNER_PIPE", "1");
        options.stdin_mode = options.stdout_mode = SubProcessStreamMode::Pipe;
        process_                                 = std::make_unique<SubProcess>();
        if (!process_->start(std::move(options)))
        {
            fail("本地助手启动失败，请检查安装后重试");
            return;
        }
        starting_ = true;
        deadline_ = SteadyClock::now() + 15s;
    }

    void AssistantPanel::fail(const char *message)
    {
        starting_ = false;
        take(view_->set_visibility(Visibility::Hidden));
        take(placeholder_->set_visibility(Visibility::Visible));
        take(status_->set_text(message));
        take(status_->set_visibility(Visibility::Visible));
        take(retry_->set_text("重试连接"));
        take(retry_text_->set_text(retry_->text()));
        take(retry_->set_visibility(Visibility::Visible));
        pending_url_.clear();
        if (process_)
        {
            process_->close_stdin();
        }
    }

    void AssistantPanel::restart()
    {
        if (closing_ || service_restart_)
        {
            return;
        }
        if (!options_)
        {
            open_request_();
            return;
        }
        focus();
        service_restart_ = true;
        starting_ = context_pending_ = restart_pending_ = false;
        pending_url_.clear();
        if (refresh_)
        {
            refresh_->close_stdin();
            refresh_.reset();
        }
        if (process_)
        {
            process_->close_stdin();
        }
        if (browser_ && !browser_->state().closed)
        {
            close_browser();
        }
        take(view_->set_visibility(Visibility::Hidden));
        take(placeholder_->set_visibility(Visibility::Visible));
        take(status_->set_text("正在重启助手并加载配置…"));
        take(retry_->set_visibility(Visibility::Collapsed));
        restart_deadline_ = SteadyClock::now() + 5s;
    }

    void AssistantPanel::update()
    {
        runtime_.pump();
        if (service_restart_)
        {
            if (browser_)
            {
                browser_->poll();
            }
            bool stopped = !process_;
            if (process_)
            {
                auto state = process_->poll();
                stopped    = state && bool(*state);
            }
            const bool closed = !browser_ || browser_->state().closed;
            if (stopped && closed)
            {
                process_.reset();
                browser_.reset();
                service_restart_ = false;
                start();
            }
            else if (SteadyClock::now() >= restart_deadline_)
            {
                service_restart_ = false;
                fail("助手尚未完成退出，请稍后点击重启助手");
            }
            return;
        }
        if (browser_)
        {
            browser_->poll();
            auto state = browser_->state();
            if (closing_)
            {
                if (state.closed)
                {
                    browser_.reset();
                    app_.request_close();
                }
                return;
            }
            if (restart_pending_)
            {
                if (state.closed)
                {
                    restart_pending_ = false;
                    start();
                }
                return;
            }
            if (state.error)
            {
                if (status_->text() != "助手页面加载失败，可重试连接")
                {
                    std::cerr << "Studio browser: " << state.error->describe() << '\n';
                }
                fail("助手页面加载失败，可重试连接");
                return;
            }
#ifdef STUDIO_ASSISTANT_WEBVIEW2
            if (process_ && state.ready && !state.loading)
#else
            if (process_ && state.cpu_frames && !state.loading)
#endif
            {
                take(view_->set_visibility(Visibility::Visible));
                take(placeholder_->set_visibility(Visibility::Collapsed));
                if (focus_pending_)
                {
                    if (window_.has_overlay() || window_.focus(view_->id()))
                    {
                        focus_pending_ = false;
                    }
                }
            }
        }
        if (refresh_)
        {
            auto exited = refresh_->poll();
            if (exited && *exited)
            {
                if ((**exited).exit_code)
                {
                    fail("助手上下文更新失败，可重试连接");
                }
                refresh_.reset();
            }
        }
        if (!starting_)
        {
            if (process_ && browser_)
            {
                auto exited = process_->poll();
                if (exited && *exited)
                {
                    fail("本地助手已退出，可重试连接");
                    process_.reset();
                }
            }
            return;
        }
        std::array<u8, 4096> data;
        auto                 count = process_->read_stdout(data, SteadyClock::now());
        if (!count && !count.error().is(ErrorKind::TimedOut))
        {
            fail("无法读取助手就绪信息，可重试连接");
            return;
        }
        if (count && *count)
        {
            pending_url_.append(reinterpret_cast<const char *>(data.data()), *count);
        }
        auto newline = pending_url_.find('\n');
        if (newline != str::npos)
        {
            // This pipe is private. Reject every origin except the generated loopback endpoint.
            auto url = pending_url_.substr(0, newline);
            if (url.ends_with('\r'))
            {
                url.pop_back();
            }
            constexpr std::string_view prefix = "http://127.0.0.1:";
            auto                       path   = url.find('/', prefix.size());
            auto port = path == str::npos ? str {} : url.substr(prefix.size(), path - prefix.size());
            if (!url.starts_with(prefix) || port.empty() || port.find_first_not_of("0123456789") != str::npos ||
                url.substr(path, 2) != "/#")
            {
                fail("助手就绪地址无效，可重试连接");
                return;
            }
            const auto origin = url.substr(0, path + 1);
#ifdef STUDIO_ASSISTANT_WEBVIEW2
            auto created = WebView2View::create(
                *view_, std::move(url),
                {.user_data_directory = Path {(Workspace::state_dir() / "webview2").native()}.path(),
                 .navigation_allowed =
                     [origin](std::string_view address)
                 {
                     return address.starts_with(origin);
                 },
                 .focus_entered =
                     [this]
                 {
                     if (!window_.has_overlay())
                     {
                         (void)window_.focus(view_->id());
                     }
                 },
                 .focus_boundary =
                     [this](bool reverse)
                 {
                     (void)window_.focus(view_->id());
                     (void)view_->traverse(reverse);
                 }});
#else
            auto engine =
                runtime_.engine(window_.native_window()->native_handle().kind == Platform::NativeHandleKind::Wayland);
            if (!engine)
            {
                fail("浏览器初始化失败，请检查 CEF 资源与沙箱配置后重试");
                return;
            }
            auto created = CefView::create_offscreen(**engine,
                                                     *view_,
                                                     std::move(url),
                                                     {.navigation_allowed =
                                                          [origin](std::string_view address)
                                                      {
                                                          return address.starts_with(origin);
                                                      },
                                                      .clipboard_write = [this](str text) -> Status
                                                      {
                                                          Platform::ClipboardData data;
                                                          data.text = std::move(text);
                                                          return app_.write_clipboard(data);
                                                      },
                                                      .clipboard_read = [this]() -> Result<str>
                                                      {
                                                          auto data = app_.read_clipboard();
                                                          if (!data)
                                                          {
                                                              return std::unexpected(data.error());
                                                          }
                                                          return std::move(data->text);
                                                      }});
#endif
            pending_url_.clear();
            if (!created)
            {
                fail(created.error().is(ErrorKind::NotFound) ? "未安装 WebView2 Runtime，请安装后重试连接"
                                                             : "助手浏览器创建失败，可重试连接");
                return;
            }
            browser_  = std::move(*created);
            starting_ = false;
            if (context_pending_)
            {
                context_pending_ = false;
                open(*options_);
            }
        }
        else if ((count && !*count) || pending_url_.size() > 4096 || SteadyClock::now() >= deadline_)
        {
            fail("助手未就绪或已被其他窗口占用，可重试连接");
        }
    }

    bool AssistantPanel::prepare_close(WindowCloseRequest &request)
    {
        if (browser_ && !browser_->state().closed)
        {
            closing_ = true;
            close_browser();
            request.reject("正在关闭助手浏览器");
            return false;
        }
        return true;
    }
} // namespace StudioProject
