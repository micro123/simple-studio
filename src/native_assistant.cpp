#include "native_assistant.hpp"
#include "workbench.hpp"
#include <libsimple/extras/crypto/crypto.hpp>
#include <nlohmann/json.hpp>
#include <thread>

namespace StudioProject
{
    namespace fs = std::filesystem;

    namespace
    {
        struct Selection final: Agent::ITargetCapability
        {
            std::weak_ptr<UiSourceBuffer> buffer;
            u64                           revision {};
            str                           snapshot;
            std::thread::id               owner = std::this_thread::get_id();

            Status check_current() const override
            {
                auto doc = buffer.lock();
                if (!doc || (std::this_thread::get_id() == owner && doc->revision() != revision))
                {
                    return std::unexpected(Error {ErrorKind::Stale, "studio", 0, "编辑版本已变化，请重新选择"});
                }
                return {};
            }
        };
    } // namespace

    NativeAssistant::NativeAssistant(Application &app, Window &window, DockWorkspace &dock, const FluentPalette &colors,
                                     fs::path project, std::function<void()> configure, std::function<void()> reload)
        : dock_(dock)
    {
        auto pane = std::make_unique<DockItem>();
        take(pane->set_key("assistant"));
        take(pane->set_header("Studio 助手"));
        take(pane->set_minimum({300, 240}));
        auto body = add<Container>(*pane, {.gap = 0}, Flow::Grid);
        take(body->set_grid_columns({GridTrack::star()}));
        take(body->set_grid_rows({GridTrack::pixels(40), GridTrack::star()}));
        auto content = add<Container>(*body, {.row = 1}, Flow::Content);
        auto toolbar = add<Container>(*body,
                                      {
                                          .height  = 40,
                                          .padding = {14, 5, 8, 5},
                                          .gap     = 2,
                                          .row     = 0
        },
                                      Flow::Row);
        auto icon    = add<Icon>(*toolbar, {
                                               .width              = 16,
                                               .height             = 16,
                                               .margin             = {0, 0, 4, 0},
                                               .vertical_alignment = Alignment::Center
        });
        take(icon->set_source({.symbol = IconSymbol::Document}));
        take(icon->set_style({.foreground = colors.accent}));
        scope_      = label(*toolbar, "整个项目", colors.secondary_text, 13, 500,
                            {.flex = 1, .vertical_alignment = Alignment::Center});
        auto button = [&](str caption, str id, auto callback)
        {
            auto b = add<Button>(*toolbar,
                                 {
                                     .height  = 30,
                                     .padding = {7, 0}
            },
                                 caption);
            take(b->set_automation_id(id));
            take(b->set_style(
                {.foreground = colors.secondary_text, .background = Color {}, .font_size = 13, .border_width = 0}));
            take(b->set_condition_style(VisualState::Hover, {.foreground = colors.text, .background = colors.hover}));
            take(b->set_corner_radius(6));
            links_.push_back(take(b->clicked.connect(std::move(callback))));
        };
        button("刷新", "RestartAssistant", std::move(reload));
        button("供应商设置", "AssistantSettings", std::move(configure));
        auto init = [&]() -> Status
        {
            auto config = configuration_path();
            if (!config)
            {
                return std::unexpected(config.error());
            }
            auto            home = Workspace::state_dir();
            std::error_code ec;
            auto            identity = fs::weakly_canonical(project, ec).u8string();
            if (ec)
            {
                return std::unexpected(Error {ErrorKind::Io, "studio", 0, "无法识别项目"});
            }
            auto digest = take(Crypto::sha256({reinterpret_cast<const u8 *>(identity.data()), identity.size()}));
            auto state  = home / "agent" / Crypto::hex_encode(digest);
            fs::create_directories(state, ec);
            if (ec)
            {
                return std::unexpected(Error {ErrorKind::Io, "studio", 0, "无法创建助手状态目录"});
            }
            auto        bin    = fs::u8path(take(current_module_path()).parent().path());
            const auto *custom = std::getenv("STUDIO_AGENT_CONFIG");
            auto        client = Agent::Assistant::create({.owner         = take(app.runtime().main_task_environment()),
                                                           .worker        = app.runtime().worker_executor(),
                                                           .app_id        = "simple-studio",
                                                           .profile       = bin / "assistant",
                                                           .configuration = fs::u8path(config->path()),
                                                           .history       = state / "native.sqlite",
                                                           .require_configuration = custom && *custom});
            if (!client)
            {
                return std::unexpected(client.error());
            }
            assistant_ = std::move(*client);
            auto added = assistant_->add_readonly(
                "studio_selection", "读取本次授权的控件、属性、源码选区和编辑版本（包括未保存内容）",
                Agent::ToolExecutor::Owner,
                [](Agent::ToolExecutionContext &call) -> Result<str>
                {
                    auto selection = std::dynamic_pointer_cast<const Selection>(call.target);
                    if (!selection)
                    {
                        return std::unexpected(Error {ErrorKind::PermissionDenied, "studio", 0, "请先选择页面"});
                    }
                    if (auto ready = selection->check_current(); !ready)
                    {
                        return std::unexpected(ready.error());
                    }
                    return selection->snapshot;
                });
            if (!added)
            {
                return added;
            }
            if (auto started = assistant_->start(); !started)
            {
                return started;
            }
            panel_ = std::make_unique<Simple::NativeGui::AssistantPanel>(
                app, window, *content, *assistant_, colors,
                std::vector<str> {"解释当前控件的布局", "如何为控件绑定数据？", "帮我排查属性未生效的原因"});
            auto archive = state / "history.sqlite";
            if (fs::is_regular_file(archive, ec))
            {
                button("旧记录", "AssistantArchive",
                       [this, archive]
                       {
                           auto history = SqliteDatabase::open(
                               {.path = Path {archive.native()}, .mode = SqliteOpenMode::ReadOnly});
                           std::vector<Agent::AssistantTurn> turns;
                           if (history)
                           {
                               auto rows = (*history)->query("SELECT c.scope,t.question,t.answer FROM turns t JOIN "
                                                             "chats c ON c.id=t.chat ORDER BY t.id DESC LIMIT 16");
                               if (rows)
                               {
                                   for (auto &row : *rows)
                                   {
                                       if (!std::ranges::all_of(row.columns,
                                                                [](auto &col)
                                                                {
                                                                    return std::holds_alternative<str>(col.value);
                                                                }))
                                       {
                                           continue;
                                       }
                                       auto field = [&](int n)
                                       {
                                           return std::get<str>(row.columns[n].value);
                                       };
                                       turns.push_back({"[" + field(0) + "] " + field(1), field(2), {}});
                                   }
                               }
                           }
                           panel_->show_archive(turns);
                       });
            }
            timer_ = take(app.runtime().scheduler()->schedule_every(
                std::chrono::milliseconds(50), PeriodicPolicy::FixedRateSkip, app.runtime().main_executor(),
                [this, &window]
                {
                    if (assistant_->busy())
                    {
                        window.request_redraw();
                    }
                }));
            restart();
            return {};
        };
        auto ready = init();
        if (!ready)
        {
            add<TextBlock>(*content, {.padding = 12}, ready.error().message)->set_wrap(true);
        }
        take(dock.register_item(std::move(pane)));
        take(dock.move("main", {"assistant"}, "main", {.group = "fields"}, dock.revision()));
        take(dock.hide("main", {"assistant"}));
    }

    NativeAssistant::~NativeAssistant()
    {
        timer_.cancel();
    }

    void NativeAssistant::restart()
    {
        if (!assistant_)
        {
            return;
        }
        std::vector<fs::path> roots;
        auto                  modules = fs::u8path(take(current_module_path()).parent().path()) / "modules";
        std::error_code       ec;
        const auto            dirs = fs::directory_options::skip_permission_denied;
        for (fs::directory_iterator it(modules, dirs, ec), end; !ec && it != end; it.increment(ec))
        {
            if (it->is_symlink(ec) || !it->is_directory(ec))
            {
                continue;
            }
            auto pack = it->path() / "assistant";
            if (!fs::is_directory(pack, ec) || fs::is_symlink(pack, ec))
            {
                continue;
            }
            auto add_pack = [&](const fs::path &path)
            {
                std::error_code ignored;
                if (fs::is_regular_file(path / "knowledge.json", ignored) &&
                    !fs::is_symlink(path / "knowledge.json", ignored) &&
                    !fs::is_symlink(path / "knowledge.sqlite", ignored))
                {
                    roots.push_back(path);
                }
            };
            add_pack(pack);
            std::error_code sub;
            for (fs::directory_iterator child(pack, dirs, sub); !sub && child != end; child.increment(sub))
            {
                if (!child->is_symlink(sub) && child->is_directory(sub))
                {
                    add_pack(child->path());
                }
            }
        }
        std::ranges::sort(roots);
        (void)assistant_->refresh(std::move(roots));
    }

    void NativeAssistant::open(const nlohmann::json &context, std::shared_ptr<UiSourceBuffer> doc, str prompt,
                               bool send)
    {
        take(dock_.show("assistant"));
        if (auto snapshot = dock_.snapshot())
        {
            for (auto &host : snapshot->hosts)
            {
                auto layout = dock_.layout(host.id);
                if (layout && layout->item("assistant"))
                {
                    take(layout->select("assistant"));
                }
            }
        }
        if (!panel_)
        {
            return;
        }
        auto name = context.value("file", "整个项目");
        take(scope_->set_text(name));
        auto summary = context;
        summary.erase("selection");
        summary.erase("catalog");
        summary.erase("properties");
        summary.erase("events");
        Agent::AssistantRequest request {
            .conversation = name,
            .module_id    = "native-gui",
            .target       = {"studio", "整个项目", "1"},
            .context      = summary.dump(),
            .question     = std::move(prompt)
        };
        if (doc)
        {
            auto target      = std::make_shared<Selection>();
            target->buffer   = doc;
            target->revision = doc->revision();
            target->snapshot = context.dump();
            if (target->snapshot.size() > 23500)
            {
                target->snapshot = "当前选区过大，请缩小范围";
            }
            request.capability = target;
            request.target     = {"page", name, std::to_string(target->revision)};
        }
        if (request.question.empty() && send)
        {
            request.question = "请解释当前选区";
        }
        panel_->compose(std::move(request), send);
    }

    void NativeAssistant::update()
    {
        if (!panel_)
        {
            return;
        }
        panel_->update();
    }
} // namespace StudioProject
