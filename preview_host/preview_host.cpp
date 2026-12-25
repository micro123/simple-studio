#include "preview_host.hpp"
#include "source.hpp"
#include "profile.hpp"
#include "widgets.hpp"
#include <libsimple/native_gui/preview_settings.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include <iostream>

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

        auto mounted = frozen.instantiate(window, component, std::move(context.ui));
        if (!mounted)
        {
            const auto &error    = mounted.error();
            auto        location = ui_error_location(error);
            throw std::runtime_error(
                location ? std::format("{}:{}:{}    {}",
                                       Path {location->file}.get_relative_path(Path {snapshot.native()}),
                                       location->line,
                                       location->column,
                                       error.message)
                         : error.message);
        }
        auto root_control = std::move(*mounted);
        auto fail         = [&](const Error &error)
        {
            failure = error.message;
            app->request_close();
        };
        auto page_error = take(root_control->errors().connect(fail));
        auto draw_error = take(window.rendering_failed.connect(fail));
        bool announced  = false;
        auto presented  = take(window.presented.connect(
            [&](const FrameStatistics &)
            {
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
        window.set_root(wrap ? wrap(std::move(root_control)) : std::move(root_control));
        take(app->run());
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
