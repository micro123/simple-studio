#include "workbench.hpp"
#include "assistant_configuration.hpp"
#ifdef STUDIO_NATIVE_ASSISTANT
#include "native_assistant.hpp"
#elif defined(STUDIO_ASSISTANT_BROWSER)
#include "assistant_panel.hpp"
#endif
#include <libsimple/core/fs/vfs.hpp>
#include <libsimple/core/utils/uuid.hpp>
#include <fstream>
#include <cstdlib>
#include <charconv>

namespace StudioProject
{
    using namespace StudioUi;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;
    using namespace std::chrono_literals;

    static Error configuration_error(str message)
    {
        return {ErrorKind::InvalidArgument, "studio.assistant-settings", 0, std::move(message)};
    }

    Result<Path> configuration_path()
    {
        const auto value = [](const char *key) -> str
        {
            const auto *text = std::getenv(key);
            return text ? text : "";
        };
        auto custom = value("STUDIO_AGENT_CONFIG");
        Path path;
        if (!custom.empty())
        {
            path = Path {custom};
        }
        else
        {
            auto directory = value("XDG_CONFIG_HOME");
            if (directory.empty())
            {
                directory = value("APPDATA");
            }
            path = directory.empty() ? Path {Vfs::physical_path(Path::standard_dir(StandardPathType::Home))} / ".config"
                                     : Path {directory};
            path = path / "simple-studio/agent.json";
        }
        if (!fs::u8path(path.path()).is_absolute())
        {
            return std::unexpected(configuration_error("请为助手配置指定绝对路径"));
        }
        return path;
    }

    // Run the existing provider validator. This checks configuration only and never contacts the provider.
    static Result<str> validate_configuration(Path path, Json config, StopToken stop)
    {
        std::error_code error;
        const auto      target = fs::u8path(path.path());
        fs::create_directories(target.parent_path(), error);
        if (error)
        {
            return std::unexpected(configuration_error("无法创建助手配置目录"));
        }

#ifdef STUDIO_NATIVE_ASSISTANT
        if (stop.stop_requested())
        {
            return std::unexpected(configuration_error("已取消保存"));
        }
        auto content = config.dump(2) + "\n";
        auto valid   = Agent::validate_assistant_configuration(content);
        if (!valid)
        {
            return std::unexpected(valid.error());
        }
        return content;
#else
        struct Candidate
        {
            fs::path path;

            ~Candidate()
            {
                std::error_code ignored;
                fs::remove(path, ignored);
            }
        } candidate {target.parent_path() / (".agent-check-" + Guid {}.to_string() + ".json")};

        auto          text = config.dump(2) + "\n";
        std::ofstream stream(candidate.path, std::ios::binary);
        stream << text;
        stream.close();
        if (!stream)
        {
            return std::unexpected(configuration_error("无法写入配置候选"));
        }
        auto executable = current_module_path();
        if (!executable)
        {
            return std::unexpected(executable.error());
        }
        SubProcessOptions options;
        options.executable = executable->parent() / "simple-agent.exe";
#ifndef _WIN32
        options.executable = executable->parent() / "simple-agent";
#endif
        options.arguments  = {"--config"};
        options.stdin_mode = options.stdout_mode = SubProcessStreamMode::Pipe;
        options.stderr_mode                      = SubProcessStreamMode::Null;
        SubProcess validator;
        if (auto started = validator.start(std::move(options)); !started)
        {
            return std::unexpected(started.error());
        }
        const auto deadline = SteadyClock::now() + 5s;
        const auto input =
            Json {
                {"config", Path {candidate.path.native()}.path()},
                {"custom", true                                 }
        }
                .dump() +
            "\n";
        auto written = validator.write_stdin({reinterpret_cast<const u8 *>(input.data()), input.size()}, deadline);
        if (!written)
        {
            return std::unexpected(written.error());
        }
        validator.close_stdin();
        str output;
        for (;;)
        {
            if (stop.stop_requested())
            {
                return std::unexpected(configuration_error("已取消保存"));
            }
            std::array<u8, 4096> buffer;
            auto                 count = validator.read_stdout(buffer, deadline);
            if (!count)
            {
                return std::unexpected(count.error());
            }
            if (!*count)
            {
                break;
            }
            output.append(reinterpret_cast<const char *>(buffer.data()), *count);
        }
        auto result = Json::parse(output, nullptr, false);
        if (!result.is_object())
        {
            return std::unexpected(configuration_error("助手配置校验未完成"));
        }
        if (result.contains("error"))
        {
            return std::unexpected(configuration_error(result["error"].get<str>()));
        }
        return text;
#endif
    }

    void Workbench::configure_assistant()
    {
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (assistant_configuration && assistant_configuration->form->is_open())
        {
            return;
        }
        if (!assistant_configuration)
        {
            assistant_configuration = std::make_unique<AssistantConfiguration>();
            auto &config            = *assistant_configuration;
            config.form             = add<FormFlyout>(*body, {});
            take(config.form->set_title("助手模型供应商"));
            take(config.form->set_automation_id("AssistantProviderSettings"));
            take(config.form->set_apply_text("保存并重启助手"));
            take(config.form->set_cancel_text("取消"));
            take(config.form->set_options(
                {.mode = OverlayMode::Modal, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            take(config.form->set_layout({.width = 540, .padding = 16, .max_width = 600, .max_height = 620}));
            auto &content = config.form->body();
            auto  layout  = content.layout();
            layout.gap    = 6;
            take(content.set_layout(layout));
            take(config.form->set_style({.foreground = colors.text,
                                         .background = colors.surface,
                                         .border     = colors.border,
                                         .accent     = colors.accent,
                                         .font_size  = 14}));
            auto *intro =
                add<TextBlock>(content, {}, "配置支持 Responses API 的服务。保存只校验配置，不发送模型请求。");
            take(intro->set_style({.foreground = colors.secondary_text}));
            config.location = add<TextBlock>(content, {}, "");
            take(config.location->set_style({.foreground = colors.secondary_text, .font_size = 12}));
            auto field = [&](str label, str id)
            {
                add<TextBlock>(content,
                               {
                                   .margin = {0, 6, 0, 0}
                },
                               label);
                auto *editor = add<TextBox>(content,
                                            {
                                                .height    = 34,
                                                .min_width = 0,
                                                .padding   = {8, 5}
                });
                editor->set_semantic_name(label);
                take(editor->set_automation_id(id));
                return editor;
            };
            config.url     = field("服务地址", "AssistantBaseUrl");
            config.model   = field("模型名称", "AssistantModel");
            config.context = field("上下文窗口（tokens）", "AssistantContextTokens");
            config.output  = field("最大输出（tokens）", "AssistantOutputTokens");
            auto *context_hint = add<TextBlock>(content, {}, "按模型实际窗口填写，最大输出须小于上下文窗口。");
            take(context_hint->set_style({.foreground = colors.secondary_text, .font_size = 12}));
            add<TextBlock>(content,
                           {
                               .margin = {0, 6, 0, 0}
            },
                           "思考等级");
            config.reasoning = add<ComboBox>(content,
                                             {
                                                 .height    = 34,
                                                 .min_width = 0,
                                                 .padding   = {8, 5}
            });
            take(config.reasoning->set_automation_id("AssistantReasoningEffort"));
            take(config.reasoning->set_item_height(28));
            take(config.reasoning->set_options({
                .entries = {{"default", str("default"), "供应商默认"},
                            {"none", str("none"), "关闭（none）"},
                            {"minimal", str("minimal"), "最低（minimal）"},
                            {"low", str("low"), "低（low）"},
                            {"medium", str("medium"), "中（medium）"},
                            {"high", str("high"), "高（high）"},
                            {"xhigh", str("xhigh"), "最高（xhigh）"}}
            }));
            auto *reasoning_hint = add<TextBlock>(content, {}, "仅对支持该参数的模型生效；默认不发送思考参数。");
            take(reasoning_hint->set_style({.foreground = colors.secondary_text, .font_size = 12}));
            add<TextBlock>(content,
                           {
                               .margin = {0, 6, 0, 0}
            },
                           "认证方式");
            config.authentication = add<ComboBox>(content,
                                                  {
                                                      .height    = 34,
                                                      .min_width = 0,
                                                      .padding   = {8, 5}
            });
            take(config.authentication->set_automation_id("AssistantAuthentication"));
            take(config.authentication->set_options({
                .entries = {{"environment", str("environment"), "环境变量"},
                            {"stored", str("stored"), "保存密钥到用户配置"},
                            {"none", str("none"), "无密钥（仅限本机 HTTP）"}}
            }));
            config.environment = field("密钥环境变量名", "AssistantKeyEnvironment");
            add<TextBlock>(content,
                           {
                               .margin = {0, 6, 0, 0}
            },
                           "API 密钥");
            config.secret = add<PasswordBox>(content,
                                             {
                                                 .height    = 34,
                                                 .min_width = 0,
                                                 .padding   = {8, 5}
            });
            take(config.secret->set_automation_id("AssistantApiKey"));
            config.secret->set_semantic_name("API 密钥");
            config.hint = add<TextBlock>(content, {}, "");
            take(config.hint->set_style({.foreground = colors.secondary_text, .font_size = 12}));
            auto *restart_note =
                add<TextBlock>(content,
                               {
                                   .margin = {0, 6, 0, 0}
            },
                               "重启会停止当前请求；已保存的会话和历史保留。密钥不会写入项目或显示在日志中。");
            take(restart_note->set_style({.foreground = colors.secondary_text, .font_size = 12}));
            take(links.add(config.authentication->selection_changed.connect(
                [this](const auto &)
                {
                    pending.push_back(
                        [this]
                        {
                            auto &c = *assistant_configuration;
                            if (c.authentication->selection().empty())
                            {
                                return;
                            }
                            const auto mode = c.authentication->selection().front().key;
                            take(c.environment->set_enabled(mode == "environment"));
                            take(c.secret->set_enabled(mode == "stored"));
                            take(c.hint->set_text(
                                mode == "stored"
                                    ? "密钥以明文保存在用户配置。已有密钥留空保留；更换服务地址时请重新填写。"
                                : mode == "environment" ? "环境变量需在启动 Studio 前设置；修改环境后请重启 Studio。"
                                                        : "仅本机回环 HTTP 服务允许省略密钥。"));
                        });
                })));
            take(links.add(config.form->closed.connect(
                [this]
                {
                    take(assistant_configuration->secret->set_text(""));
                })));
            take(links.add(config.form->submit_requested.connect(
                [this](u64 request)
                {
                    pending.push_back(
                        [this, request]
                        {
                            auto &c = *assistant_configuration;
                            Json  value {
                                {"base_url", c.url->buffer().text()  },
                                {"model",    c.model->buffer().text()}
                            };
                            for (const auto &[name, editor] :
                                 std::initializer_list<std::pair<const char *, TextBox *>> {
                                     {"context_tokens",    c.context},
                                     {"max_output_tokens", c.output }
                            })
                            {
                                auto          text = editor->buffer().text();
                                std::uint64_t number {};
                                const auto [end, code] =
                                    std::from_chars(text.data(), text.data() + text.size(), number);
                                if (code != std::errc() || end != text.data() + text.size() || !number)
                                {
                                    take(c.form->complete(request, "上下文窗口与最大输出须填写正整数（tokens）"));
                                    return;
                                }
                                value[name] = number;
                            }
                            const auto effort = c.reasoning->selection().front().key;
                            if (effort != "default")
                            {
                                value["reasoning_effort"] = effort;
                            }
                            const auto mode = c.authentication->selection().front().key;
                            if (mode == "environment")
                            {
                                value["api_key_env"] = c.environment->buffer().text();
                            }
                            if (mode == "stored")
                            {
                                auto key = c.secret->buffer().text();
                                if (key.empty() && c.original.value("base_url", "") == c.url->buffer().text())
                                {
                                    key = c.original.value("api_key", "");
                                }
                                if (key.empty())
                                {
                                    take(c.form->complete(request, "请输入当前服务的 API 密钥"));
                                    return;
                                }
                                value["api_key"] = std::move(key);
                            }
                            if (tool_job.task)
                            {
                                take(c.form->complete(request, "请等待当前工具完成"));
                                return;
                            }
                            start_tool(
                                "保存助手供应商配置",
                                [path = c.path, value = std::move(value)](StopToken stop)
                                {
                                    return validate_configuration(path, value, stop);
                                },
                                [this, request](Result<str> result)
                                {
                                    auto &c = *assistant_configuration;
                                    if (c.form->pending_request() != request)
                                    {
                                        return;
                                    }
                                    if (result)
                                    {
                                        auto writer = AtomicFileWriter::create(c.path);
                                        if (!writer)
                                        {
                                            result = std::unexpected(
                                                configuration_error("无法保存助手配置，请检查访问权限"));
                                        }
                                        else if (auto written = writer->write(
                                                     {reinterpret_cast<const u8 *>(result->data()), result->size()});
                                                 !written)
                                        {
                                            result = std::unexpected(configuration_error("无法写入助手配置"));
                                        }
                                        else if (auto outcome = writer->commit(); !outcome.succeeded())
                                        {
                                            result = std::unexpected(configuration_error(
                                                outcome.published() ? "配置已发布，但未确认持久化；请重新打开核对"
                                                                    : "配置保存失败，请重新打开设置"));
                                        }
                                    }
                                    take(c.form->complete(request, result ? str {} : result.error().message));
                                    if (result)
                                    {
                                        restart_assistant();
                                    }
                                });
                        });
                })));
        }
        auto &config = *assistant_configuration;
        auto  path   = configuration_path();
        if (!path)
        {
            note(path.error().message);
            return;
        }
        config.path                 = *path;
        config.configuration_exists = false;
        config.original             = Json::object();
        str issue;
        if (auto observed = observe_file(config.path))
        {
            config.configuration_exists = true;
            config.original =
                Json::parse(std::ifstream(fs::u8path(config.path.path()), std::ios::binary), nullptr, false);
            if (!config.original.is_object() ||
                !std::ranges::all_of(config.original.items(),
                                     [](const auto &item)
                                     {
                                         return item.key() == "context_tokens" || item.key() == "max_output_tokens"
                                                    ? item.value().is_number_unsigned()
                                                    : item.value().is_string();
                                     }))
            {
                config.original = Json::object();
                issue           = "现有配置格式错误，可在此修正并保存。";
            }
        }
        else if (observed.error().kind != ErrorKind::NotFound)
        {
            note(observed.error().kind == ErrorKind::PermissionDenied
                     ? "无法读取助手配置，请检查文件或所在目录的访问权限"
                     : "无法读取助手配置：" + observed.error().message);
            return;
        }
        auto env = [](const char *name, const char *fallback) -> str
        {
            const auto *text = std::getenv(name);
            return text && *text ? text : fallback;
        };
        take(config.url->set_text(
            config.original.value("base_url", env("OPENAI_BASE_URL", "https://api.openai.com/v1"))));
        take(config.model->set_text(config.original.value("model", env("OPENAI_MODEL", "gpt-4.1-mini"))));
        take(config.context->set_text(std::to_string(config.original.value("context_tokens", std::uint64_t {128000}))));
        take(config.output->set_text(std::to_string(config.original.value("max_output_tokens", std::uint64_t {8192}))));
        auto effort = config.original.value("reasoning_effort", "default");
        take(config.reasoning->set_selection({
            {effort, effort}
        }));
        take(config.environment->set_text(config.original.value("api_key_env", "STUDIO_AGENT_API_KEY")));
        take(config.secret->set_text(""));
        str mode = config.original.contains("api_key")                                       ? "stored"
                   : config.original.contains("api_key_env") || !config.configuration_exists ? "environment"
                                                                                             : "none";
        if (!config.configuration_exists)
        {
            take(config.environment->set_text("OPENAI_API_KEY"));
        }
        take(config.authentication->set_selection({
            {mode, mode}
        }));
        take(config.environment->set_enabled(mode == "environment"));
        take(config.secret->set_enabled(mode == "stored"));
        take(config.location->set_text(std::getenv("STUDIO_AGENT_CONFIG")
                                           ? "保存位置：STUDIO_AGENT_CONFIG 指定的用户配置"
                                           : "保存位置：用户目录 / simple-studio / agent.json"));
        take(config.hint->set_text(issue.empty() ? "环境变量需在启动 Studio 前设置。已有密钥不会回显；保存后重启加载。"
                                                 : issue));
        take(config.form->open_from(*popup_anchor));
        window.focus(config.url->id());
    }

    void Workbench::restart_assistant()
    {
#ifdef STUDIO_NATIVE_ASSISTANT
        native_assistant->restart();
        note("已刷新助手，下一次发送使用新配置");
#elif defined(STUDIO_ASSISTANT_BROWSER)
        assistant_panel->restart();
        note("正在重启助手，已保存会话和历史保留");
#else
        if (assistant_restart_pending)
        {
            return;
        }
        if (!assistant_process)
        {
            ask_assistant();
            return;
        }
        assistant_process->close_stdin();
        assistant_restart_pending  = true;
        assistant_restart_deadline = SteadyClock::now() + 5s;
        note("正在重启助手，已保存会话和历史保留");
#endif
    }
} // namespace StudioProject
