#include "preview_host.hpp"
#include "source.hpp"
#include "profile.hpp"
#include "widgets.hpp"
#include <libsimple/native_gui/preview_settings.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include <iostream>
#include <fstream>

using namespace StudioUi;
using namespace Simple::NativeDesigner;
namespace fs = std::filesystem;

int StudioPreview::run(int    argc,
                       char **argv,
                       std::function<Status(Page)>
                           configure,
                       std::function<std::unique_ptr<Control>(std::unique_ptr<UiComponent>)>
                           wrap)
try
{
    str               directory, project, page;
    bool              alternate {};
    CommandLineParser parser;
    take(parser.add_option("snapshot", directory, 's', "DIR", "工作台临时快照"));
    take(parser.add_option("project", project, 'p', "DIR", "项目资源目录"));
    take(parser.add_option("entry", page, 'i', "PAGE.gui", "相对入口"));
    take(parser.add_flag("alternate", alternate, 0, "使用第二组预览参数"));
    bool force_dark {}, force_light {};
    str  sample_mode;
    str  language;
    take(parser.add_flag("dark", force_dark, 0, "使用深色主题"));
    take(parser.add_flag("light", force_light, 0, "使用浅色主题"));
    take(parser.add_option("sample-mode", sample_mode, 0, "MODE", "设计数据场景"));
    take(parser.add_option("language", language, 0, "LANG", "画布语言"));
    take(parser.parse(CommandLineArguments::from_argv(argc, argv)));
    if (directory.empty() || project.empty() || page.empty() || !parser.positionals().empty())
    {
        throw std::runtime_error("请通过工作台 F7 启动项目预览");
    }

    const auto root     = fs::canonical(project);
    const auto snapshot = fs::canonical(directory);
    const auto entry    = fs::path(page);
    if (entry.has_root_path() || entry != entry.lexically_normal() || *entry.begin() == "..")
    {
        throw std::runtime_error("需要项目内的入口文件");
    }
    const auto source = take(StudioSource::resolve(snapshot, Path {(snapshot / entry).native()}));
    take(register_ui_controls());
    take(register_preview_models());
    auto document = take(UiDocument::load(Path {source.native()}));
    auto frozen   = take(document.freeze_imports(
        [&](const Path &file)
        {
            return StudioSource::resolve(snapshot, file).has_value();
        }));
    auto config   = take(StudioProfile::read(root, entry));
    if (force_dark || force_light)
    {
        config["dark"] = force_dark;
    }
    if (!language.empty())
    {
        config["language"] = language;
    }
    StudioProfile::apply_sample(config, sample_mode);
    if (alternate)
    {
        if (!config.contains("alternate") || config.at("alternate").empty())
        {
            throw std::runtime_error("请先在预览配置中设置 alternate");
        }
        for (const auto &[key, value] : config.at("alternate").items())
        {
            if (key != "width" && key != "height" && key != "language" && key != "dark" && key != "font_size")
            {
                throw std::runtime_error("第二组只支持尺寸、语言、主题和字号");
            }
            config[key] = value;
        }
    }
    const auto &components = document.source_snapshot()->components;
    const auto  component  = config.value("component", components.size() == 1 ? components.front().name : str {"Main"});
    PreviewSettingsInput input;
    input.width         = config.contains("width") ? config.at("width").dump() : input.width;
    input.height        = config.contains("height") ? config.at("height").dump() : input.height;
    input.font_size     = config.contains("font_size") ? config.at("font_size").dump() : input.font_size;
    input.language      = config.value("language", input.language);
    input.font_family   = config.value("font_family", input.font_family);
    input.resource_root = Path {root.native()}.path();
    StudioProfile::model_resources(input, config);
    const bool dark     = config.value("dark", false);
    input.resources     = take(StudioProfile::resources(root, config, input.language, dark)).dump();
    const auto settings = take(parse_preview_settings(input));
    auto       context  = take(make_preview_context(settings, dark));
    if (config.contains("definitions"))
    {
        auto base               = take(StudioProfile::definitions(root, config));
        context.ui.i18n_domain  = base->domain();
        context.ui.i18n_context = config.value("context", str {});
        std::vector<std::shared_ptr<const I18n::Catalog>> catalogs;
        if (config.contains("catalog"))
        {
            auto path = take(StudioProfile::local(root, config.at("catalog").get<fs::path>()));
            catalogs.push_back(take(I18n::load_catalog_file(path, *base)));
        }
        auto locale               = take(I18n::prepare_snapshot(settings.language, {}, {base}, std::move(catalogs)));
        context.ui.locale_context = take(I18n::LocaleContext::create(locale));
    }
    ApplicationOptions options;
    options.window.title  = "Simple Studio - Preview / " + component;
    options.window.width  = settings.width;
    options.window.height = settings.height;
    if (std::ranges::any_of(document.source_snapshot()->nodes,
                            [&](const UiSourceNode &node)
                            {
                                return !node.dynamic && node.component == component && node.type == "TitleBar";
                            }))
    {
        options.window.style =
            Platform::WindowStyle::Bare | Platform::WindowStyle::Resizable | Platform::WindowStyle::CloseButton;
    }
    options.rendering = take(software_backend());
    FontSource font;
    if (config.contains("font_file"))
    {
        auto            file     = config.at("font_file").get<fs::path>();
        auto            absolute = root / file;
        std::error_code ec;
        if (file.has_root_path() || file.empty() || *file.begin() == ".." || fs::canonical(absolute, ec) != absolute ||
            !fs::is_regular_file(absolute, ec))
        {
            throw std::runtime_error("需要项目内的字体文件");
        }
        font = {Path {absolute.native()}, config.value("face_index", 0)};
    }
    else
    {
        font = take(resolve_system_font(settings.font_family, U"0Aa"));
    }
    options.default_font = Platform::Text::FontRegistration {.path       = font.path.to_string(),
                                                             .family     = settings.font_family,
                                                             .face_index = font.face_index};
    auto app             = take(Application::create(std::move(options)));
    str  failure;
    {
        auto      &window = app->window();
        const auto colors = fluent_palette(dark);
        take(window.set_theme({.foreground  = colors.text,
                               .border      = colors.border,
                               .accent      = colors.focus,
                               .font_size   = settings.font_size,
                               .font_family = settings.font_family}));
        take(window.set_background(colors.canvas));
        std::vector<str> extra;
        if (configure)
        {
            auto builtin = ui_control_names(TypeDB::instance().snapshot());
            take(configure({*app, context.ui, settings, component, dark}));
            auto registered = ui_control_names(TypeDB::instance().snapshot());
            std::ranges::set_difference(registered, builtin, std::back_inserter(extra));
        }

        auto         holder  = std::make_unique<UiHost>(window);
        auto        *live    = holder.get();
        UiComponent *current = nullptr;
        if (wrap)
        {
            auto mounted = take(frozen.instantiate(window, component, std::move(context.ui)));
            current      = mounted.get();
            window.set_root(wrap(std::move(mounted)));
        }
        else
        {
            window.set_root(std::move(holder));
            take(live->show(frozen, component, context.ui));
            current = live->component();
        }
        auto fail = [&](const Error &error)
        {
            failure = error.message;
            app->request_close();
        };
        auto page_error = take(current->errors().connect(fail));
        auto draw_error = take(window.rendering_failed.connect(fail));
        auto sources    = [](const UiDocument &document)
        {
            std::vector<str> digests;
            for (auto &source : document.source_snapshots())
            {
                digests.push_back(source->digest);
            }
            return digests;
        };
        auto displayed = sources(frozen);
        bool announced = false;
        str  refreshed;
        bool check    = false;
        auto timer    = take(app->runtime().scheduler()->schedule_every(std::chrono::milliseconds(100),
                                                                        PeriodicPolicy::FixedRateSkip,
                                                                        app->runtime().main_executor(),
                                                                        [&]
                                                                        {
                                                                         if (!wrap && fs::exists(snapshot / "update"))
                                                                         {
                                                                             check = true;
                                                                             window.request_redraw();
                                                                         }
                                                                        }));
        auto updating = take(app->updating.connect(
            [&]
            {
                if (!std::exchange(check, false))
                {
                    return;
                }
                try
                {
                    u64           generation {};
                    bool          resources {};
                    std::ifstream marker(snapshot / "update");
                    if (!(marker >> generation >> resources))
                    {
                        throw std::runtime_error("预览版本无效");
                    }
                    marker.close();
                    fs::remove(snapshot / "update");
                    auto next      = snapshot / "next";
                    auto doc       = take(UiDocument::load(Path {(next / entry).native()}));
                    auto candidate = take(doc.freeze_imports(
                        [&](const Path &path)
                        {
                            return StudioSource::resolve(next, path).has_value();
                        }));
                    bool retained  = false;
                    if (resources)
                    {
                        auto changed = take(StudioProfile::read(root, entry));
                        StudioProfile::apply_sample(changed, sample_mode);
                        auto copy          = input;
                        copy.resources     = take(StudioProfile::resources(root, changed, input.language, dark)).dump();
                        auto next_settings = take(parse_preview_settings(copy));
                        auto replacement   = take(make_preview_context(next_settings, dark));
                        auto ui            = context.ui;
                        ui.resources       = replacement.ui.resources;
                        if (displayed == sources(candidate))
                        {
                            // Validate new bindings against an unmounted candidate before notifying the active page.
                            auto validated = take(candidate.instantiate(window, component, ui));
                            next_settings.resources.try_emplace("background", str {dark ? "#18212c" : "#ffffff"});
                            take(context.ui.resources->set_snapshot(std::move(next_settings.resources)));
                            retained = true;
                        }
                        else
                        {
                            take(live->show(candidate, component, ui));
                            context.ui = std::move(ui);
                        }
                    }
                    else
                    {
                        auto result = live->refresh(candidate, component);
                        if (!result)
                        {
                            auto at = ui_error_location(result.error());
                            throw std::runtime_error((at ? std::format("{}:{}:{} ",
                                                                       fs::path(at->file).filename().string(),
                                                                       at->line,
                                                                       at->column)
                                                         : str {}) +
                                                     result.error().message);
                        }
                        retained = *result;
                    }
                    if (!retained)
                    {
                        page_error = take(live->component()->errors().connect(fail));
                    }
                    displayed = sources(candidate);
                    refreshed = retained ? (resources ? "资源已更新 · 已保留控件" : "已保留控件") : "已重新挂载";
                    window.request_redraw();
                }
                catch (const std::exception &error)
                {
                    str text = error.what();
                    std::ranges::replace(text, '\n', ' ');
                    std::cout << "REJECT " << text.substr(0, 2048) << std::endl;
                }
            }));

        auto presented = take(window.presented.connect(
            [&](const FrameStatistics &)
            {
                if (!refreshed.empty())
                {
                    std::cout << "SHOWN " << std::exchange(refreshed, {}) << std::endl;
                }
                if (announced || !failure.empty())
                {
                    return;
                }
                announced = true;
                for (const auto &name : extra)
                {
                    std::cout << "CONTROL " << name << '\n';
                }
                std::cout << "READY " << component << "  " << settings.width << " × " << settings.height << " dp  "
                          << settings.language << "  " << font.path.filename() << (alternate ? "  B" : "  A")
                          << (dark ? "  深色" : "  浅色") << std::endl;
            }));

        take(app->run());
        timer.cancel();
    }
    take(app->shutdown());
    if (!failure.empty())
    {
        throw std::runtime_error(failure);
    }
    return 0;
}
catch (const std::exception &error)
{
    str message = error.what();
    std::replace(message.begin(), message.end(), '\n', ' ');
    std::replace(message.begin(), message.end(), '\r', ' ');
    std::cout << "ERROR " << message << std::endl;
    return 1;
}
