#ifdef STUDIO_MARKDOWN_VIEW
#include <libsimple/native_gui/markdown_view.hpp>
#endif
#include "preview_host.hpp"
#include "canvas_session.hpp"
#include "canvas_texture.hpp"
#include "script_session.hpp"
#include <libsimple/native_gui/automation_endpoint.hpp>
#include "source.hpp"
#include "profile.hpp"
#include "widgets.hpp"
#include <libsimple/native_gui/preview_settings.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/native_gui/vulkan_backend.hpp>
#include <libsimple/native_gui/gpu_controls.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include <libsimple/image/png.hpp>
#include <iostream>
#include <fstream>
#include <cstring>
#include <cmath>

using namespace StudioUi;
using namespace Simple::NativeDesigner;
namespace fs = std::filesystem;

int StudioPreview::run(int argc, char **argv, Host host)
try
{
    str               directory, project, page, requested_component;
    bool              alternate {}, editor_mode {}, running {};
    str               automation, canvas_id, review_output, scene_profile;
    float             canvas_scale {1};
    u64               review_budget {80 * 1024 * 1024};
    bool              software {};
    CommandLineParser parser;
    take(parser.add_option("snapshot", directory, 's', "DIR", "工作台临时快照"));
    take(parser.add_option("project", project, 'p', "DIR", "项目资源目录"));
    take(parser.add_option("entry", page, 'i', "PAGE.gui", "相对入口"));
    take(parser.add_option("component", requested_component, 0, "NAME", "指定预览组件"));
    take(parser.add_flag("alternate", alternate, 0, "使用第二组预览参数"));
    take(parser.add_flag("editor", editor_mode, 0, "工作台中央画布会话"));
    take(parser.add_flag("run", running, 0, "以运行模式开始会话"));
    take(parser.add_option("automation", automation, 0, "ID", "显式开放本机会话自动化"));
    take(parser.add_option("canvas", canvas_id, 0, "ID", "共享 GPU 画布会话"));
    take(parser.add_option<float>("canvas-scale", canvas_scale, 0, "SCALE", "画布像素比例"));
    take(parser.add_flag("software", software, 0, "宿主没有 GPU 后端，使用软件画布"));
    take(parser.add_option("review-export", review_output, 0, "DIR", "冻结候选的本地静态审阅导出"));
    take(parser.add_option("scene-profile", scene_profile, 0, "FILE", "冻结快照内的受限场景配置"));
    take(parser.add_option<u64>("review-budget", review_budget, 0, "BYTES", "场景剩余产物预算"));
    bool force_dark {}, force_light {};
    str  sample_mode;
    str  language;
    take(parser.add_flag("dark", force_dark, 0, "使用深色主题"));
    take(parser.add_flag("light", force_light, 0, "使用浅色主题"));
    take(parser.add_option("sample-mode", sample_mode, 0, "MODE", "设计数据场景"));
    take(parser.add_option("language", language, 0, "LANG", "画布语言"));
    take(parser.parse(CommandLineArguments::from_argv(argc, argv)));
    std::cout << "PHASE load-source" << std::endl;
    if (directory.empty() || project.empty() || page.empty() || !parser.positionals().empty())
    {
        throw std::runtime_error("请通过工作台 F7 启动项目预览");
    }

    const auto root          = fs::canonical(project);
    const auto snapshot      = fs::canonical(directory);
    const bool review_export = !review_output.empty();
    if (review_export &&
        (root != snapshot || editor_mode || running || host.wrap || host.native_runtime || !automation.empty()))
    {
        throw std::runtime_error("静态审阅仅允许冻结快照和内置宿主");
    }
    const auto entry = fs::path(page);
    if (entry.has_root_path() || entry != entry.lexically_normal() || *entry.begin() == "..")
    {
        throw std::runtime_error("需要项目内的入口文件");
    }
    const auto source = take(StudioSource::resolve(snapshot, Path {(snapshot / entry).native()}));
    take(register_gpu_controls());
#ifdef STUDIO_MARKDOWN_VIEW
    take(register_markdown_view());
#endif
    take(register_preview_models());
    auto document = take(UiDocument::load(Path {source.native()}));
    auto frozen   = take(document.freeze_imports(
        [&](const Path &file)
        {
            return StudioSource::resolve(snapshot, file).has_value();
        }));
    auto config   = take(StudioProfile::read(root, entry));
    if (!scene_profile.empty())
    {
        if (!review_export)
        {
            throw std::runtime_error("场景配置仅用于静态冻结导出");
        }
        const auto relative = fs::u8path(scene_profile).lexically_relative(snapshot);
        const auto path     = take(StudioProfile::local(snapshot, relative));
        auto       override = take(StudioProfile::parse_object(take(read_ui_source_file(path)).text));
        for (const auto &[key, value] : override.items())
        {
            if (key != "width" && key != "height" && key != "dark" && key != "language" && key != "sample" &&
                key != "design_sample")
            {
                throw std::runtime_error("场景不允许覆盖路径或宿主配置");
            }
            config[key] = value;
        }
        config = take(StudioProfile::parse(config.dump()));
    }
    std::cout << "PHASE configure-preview" << std::endl;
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
    const auto  component =
        requested_component.empty()
            ? config.value("component", components.size() == 1 ? components.front().name : str {"Main"})
            : requested_component;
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
    if (!scene_profile.empty())
    {
        if ((canvas_scale != 1 && canvas_scale != 1.5f && canvas_scale != 2) ||
            u64(settings.width) * settings.height > 2'000'000 ||
            std::ceil(settings.width * canvas_scale) * std::ceil(settings.height * canvas_scale) * 4 > 32 * 1024 * 1024)
        {
            throw std::runtime_error("场景有效尺寸或像素预算超限");
        }
    }
    auto context = take(make_preview_context(settings, dark));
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
    if (review_export)
    {
        options.platform.offscreen_scale = canvas_scale;
        options.window.visible           = false;
    }
    if (std::ranges::any_of(document.source_snapshot()->nodes,
                            [&](const UiSourceNode &node)
                            {
                                return !node.dynamic && node.component == component && node.type == "TitleBar";
                            }))
    {
        options.window.style =
            Platform::WindowStyle::Bare | Platform::WindowStyle::Resizable | Platform::WindowStyle::CloseButton;
    }
    if (editor_mode)
    {
        if (canvas_id.empty())
        {
            throw std::runtime_error("编辑与运行会话需要 Studio 画布");
        }
        options.platform.offscreen_scale = canvas_scale;
        options.window.style             = Platform::WindowStyle::Bare;
        options.window.visible           = true;
    }
    options.rendering = software      ? take(software_backend())
                        : editor_mode ? take(vulkan_backend())
                                      : take(automatic_backend(take(vulkan_backend())));
    std::unique_ptr<StudioCanvas::TextureServer> textures;
    if (editor_mode && !software)
    {
        textures = std::make_unique<StudioCanvas::TextureServer>(canvas_id);
    }
    std::cout << "PHASE resolve-font" << std::endl;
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
    std::cout << "PHASE create-renderer" << std::endl;
    auto app = take(Application::create(std::move(options)));
    std::cout << "PHASE mount-component" << std::endl;
    str failure;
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
        if (review_export)
        {
            take(load_studio_icons(*app, false));
            window.set_animations_enabled(false);
        }
        else if (host.configure)
        {
            auto builtin = ui_control_names(TypeDB::instance().snapshot());
            take(host.configure({*app, context.ui, settings, component, dark, editor_mode, false, frozen}));
            auto registered = ui_control_names(TypeDB::instance().snapshot());
            std::ranges::set_difference(registered, builtin, std::back_inserter(extra));
        }

        auto fail = [&](const Error &error)
        {
            failure = error.message;
            app->request_close();
        };
        Connection                          page_error;
        auto                                holder  = std::make_unique<UiHost>(window);
        auto                               *live    = holder.get();
        UiComponent                        *current = nullptr;
        std::unique_ptr<CanvasSession>      editor;
        std::unique_ptr<AutomationEndpoint> driver;
        {
            std::unique_ptr<Control> content = std::move(holder);
            if (host.wrap)
            {
                content = host.wrap(std::move(content));
            }
            if (editor_mode)
            {
                editor    = std::make_unique<CanvasSession>(*app, *live, snapshot, dark);
                auto view = std::make_unique<Viewbox>();
                take(view->set_design_size({float(settings.width), float(settings.height)}));
                view->append(std::move(content));
                window.set_root(std::move(view));
            }
            else
            {
                window.set_root(std::move(content));
            }
            take(live->show(frozen, component, context.ui));
            if (host.mounted)
            {
                take(host.mounted({*app, context.ui, settings, component, dark, editor_mode, false, frozen},
                                  *live->component()));
            }
            if (editor)
            {
                editor->loaded(frozen);
            }
            current = live->component();
        }
        auto script          = std::make_shared<ScriptSession>();
        auto active_document = frozen;
        auto edit_context    = context.ui;
        if (editor)
        {
            editor->validate = [&](const std::map<str, str> &files) -> Status
            {
                const auto directory = snapshot / "validation";
                for (const auto &[name, text] : files)
                {
                    auto output = directory / fs::u8path(name);
                    fs::create_directories(output.parent_path());
                    std::ofstream(output, std::ios::binary) << text;
                }
                auto page = UiDocument::load(Path {(directory / entry).native()});
                if (!page)
                {
                    return std::unexpected(page.error());
                }
                auto frozen = page->freeze_imports(
                    [&](const Path &path)
                    {
                        return StudioSource::resolve(directory, path).has_value();
                    });
                if (!frozen)
                {
                    return std::unexpected(frozen.error());
                }
                auto candidate = frozen->instantiate(window, component, context.ui);
                if (!candidate)
                {
                    return std::unexpected(candidate.error());
                }
                if (editor->running())
                {
                    auto supported = editor->refresh_properties(*frozen, false);
                    if (!supported)
                    {
                        return std::unexpected(supported.error());
                    }
                    if (!*supported)
                    {
                        return StudioProfile::invalid("此修改需要重新创建页面，请停止后编辑");
                    }
                }
                return {};
            };
            editor->changing_mode = [&](bool run) -> Status
            {
                if (host.native_runtime)
                {
                    take(live->reset());
                    auto reset = take(make_preview_context(settings, dark));
                    if (host.configure)
                    {
                        take(host.configure({*app, reset.ui, settings, component, dark, true, run, active_document}));
                    }
                    edit_context = reset.ui;
                    context.ui   = reset.ui;
                    take(live->show(active_document, component, context.ui));
                    if (host.mounted)
                    {
                        take(host.mounted({*app, context.ui, settings, component, dark, true, run, active_document},
                                          *live->component()));
                    }
                    page_error = take(live->component()->errors().connect(fail));
                    editor->loaded(active_document);
                    editor->notify(run ? "原生模拟运行中 · 仅修改已有元素属性" : "原生设计数据已重置");
                    return {};
                }
                if (!run)
                {
                    auto reset              = take(make_preview_context(settings, dark));
                    reset.ui.locale_context = edit_context.locale_context;
                    edit_context            = std::move(reset.ui);
                    take(live->reset());
                    take(live->show(active_document, component, edit_context));
                    context.ui = edit_context;
                    take(script->stop());
                    take(live->set_enabled(true));
                    page_error = take(live->component()->errors().connect(fail));
                    editor->loaded(active_document);
                    return {};
                }
                auto manifest = StudioProfile::Json::parse(std::ifstream(snapshot / "app.json"), nullptr, false);
                if (!manifest.is_object() || !manifest.contains("script"))
                {
                    return {};
                }
                const auto &spec = manifest["script"];
                if (!spec.is_object() || !spec.contains("entry") || !spec["entry"].is_string())
                {
                    return StudioProfile::invalid("脚本入口无效");
                }
                if (spec.value("desktop", false) || (spec.contains("services") && !spec["services"].empty()) ||
                    manifest.contains("module"))
                {
                    return StudioProfile::invalid("此工程需要项目专属运行宿主：桌面服务或原生模块尚未接入通用会话");
                }
                auto entry = StudioProfile::local(snapshot, fs::u8path(spec["entry"].get<str>()));
                if (!entry)
                {
                    return std::unexpected(entry.error());
                }
                const str backend = entry->extension() == ".lua" ? "lua" : entry->extension() == ".py" ? "python" : "";
                if (backend.empty())
                {
                    return StudioProfile::invalid("运行会话支持 Lua 或 Python 入口");
                }
                auto plugins = Path::app_binary_dir() / "libsimple/plugins";
                if (auto configured = std::getenv("STUDIO_SCRIPT_PLUGIN_DIR"))
                {
                    plugins = Path {configured};
                }
                ScriptUiProjectionOptions projection;
                for (const auto &[key, value] : settings.resources)
                {
                    if (!key.starts_with("script."))
                    {
                        projection.resources.emplace(key, value);
                    }
                }
                projection.items = spec.value("items", str {});
                take(live->set_enabled(false));
                auto started = script->start(*app, *entry, backend, plugins, edit_context, std::move(projection),
                                             [&](Result<UiContext> ui)
                                             {
                                                 if (!ui)
                                                 {
                                                     editor->run_failed("运行失败：" + ui.error().message);
                                                     return;
                                                 }
                                                 auto shown = live->show(active_document, component, *ui);
                                                 take(live->set_enabled(true));
                                                 if (!shown)
                                                 {
                                                     editor->run_failed("运行失败：" + shown.error().message);
                                                     return;
                                                 }
                                                 context.ui = std::move(*ui);
                                                 page_error = take(live->component()->errors().connect(fail));
                                                 editor->loaded(active_document);
                                                 editor->notify("脚本运行中 · 属性修改同步到 Studio 草稿");
                                             });
                if (!started)
                {
                    take(live->set_enabled(true));
                }
                return started;
            };
            if (running)
            {
                editor->set_running(true);
            }
        }
        if (!automation.empty())
        {
            driver = take(AutomationEndpoint::start(*app,
                                                    {.application_id           = automation,
                                                     .allow_input              = true,
                                                     .allow_read_content       = true,
                                                     .allow_actions            = true,
                                                     .allow_edit               = true,
                                                     .allow_window_management  = true,
                                                     .allow_screenshots        = true,
                                                     .allow_inspection_control = true}));
        }
        page_error                             = take(current->errors().connect(fail));
        auto                        draw_error = take(window.rendering_failed.connect(fail));
        std::optional<ScreenshotId> review_capture;
        const auto                  review_deadline = SteadyClock::now() + std::chrono::seconds(15);
        auto                        review_update   = take(app->updating.connect(
            [&]
            {
                if (!review_export || !failure.empty())
                {
                    return;
                }
                try
                {
                    if (SteadyClock::now() >= review_deadline)
                    {
                        throw std::runtime_error("静态审阅首帧超时");
                    }
                    if (!review_capture)
                    {
                        review_capture = take(window.request_screenshot());
                        return;
                    }
                    auto shot = take(window.take_screenshot(*review_capture));
                    if (!shot)
                    {
                        return;
                    }
                    auto sample = take(window.inspect(
                        {.max_nodes = 4096, .max_depth = 128, .max_bytes = 4 * 1024 * 1024, .layout_evidence = true}));
                    if (sample.truncated || sample.nodes.empty() || !sample.nodes.front().has_layout)
                    {
                        throw std::runtime_error("静态审阅缺少完整同帧控件树");
                    }
                    if (sample.window != shot->window || sample.frame.submitted != shot->frame.submitted)
                    {
                        review_capture.reset();
                        return;
                    }
                    auto bytes =
                        take(Simple::Image::encode_png(shot->pixels.pixels, shot->pixels.width, shot->pixels.height));
                    if (!scene_profile.empty() && bytes.size() > 32 * 1024 * 1024)
                    {
                        throw std::runtime_error("画板PNG超过32MiB");
                    }
                    const auto output = fs::path(review_output);
                    fs::create_directories(output);
                    std::map<str, str> source_digests;
                    for (const auto &source : frozen.source_snapshots())
                    {
                        const auto relative =
                            fs::u8path(Path {source->file}.path()).lexically_relative(snapshot).generic_string();
                        source_digests[relative] = source->digest;
                    }
                    const auto normalize = [&](UiSourceLocation &location)
                    {
                        if (location.file.empty())
                        {
                            return;
                        }
                        const auto relative =
                            fs::u8path(Path {location.file}.path()).lexically_relative(snapshot).generic_string();
                        location.file = source_digests.contains(relative) ? relative : str {};
                    };
                    for (auto &node : sample.nodes)
                    {
                        normalize(node.origin.source);
                        for (auto &property : node.properties)
                        {
                            normalize(property.declaration);
                        }
                        for (auto &binding : node.bindings)
                        {
                            normalize(binding.source);
                        }
                        for (auto &origin : node.style_origins)
                        {
                            normalize(origin.source);
                        }
                        for (auto &contribution : node.style_contributions)
                        {
                            normalize(contribution.origin.source);
                        }
                    }
                    StudioCanvas::Json result {
                        {"window",         u64(sample.window)                                           },
                        {"scene",          sample.scene                                                 },
                        {"sources",        source_digests                                               },
                        {"scale",          shot->scale                                                  },
                        {"logical_size",   shot->logical_size                                           },
                        {"pixels",         Point {float(shot->pixels.width), float(shot->pixels.height)}},
                        {"renderer",       int(shot->frame.renderer_api)                                },
                        {"layout_partial", sample.layout_evidence_partial                               },
                        {"frame",          shot->frame.submitted                                        },
                        {"nodes",          sample.nodes                                                 },
                        {"component",      component                                                    },
                        {"width",          settings.width                                               },
                        {"height",         settings.height                                              },
                        {"gpu",            window.statistics().renderer_api != RenderApi::Software      }
                    };
                    if (!scene_profile.empty() && result.dump().size() > 4 * 1024 * 1024)
                    {
                        throw std::runtime_error("画板诊断超过4MiB");
                    }
                    if (!scene_profile.empty() &&
                        (bytes.size() > review_budget || result.dump().size() > review_budget - bytes.size()))
                    {
                        throw std::runtime_error("画板产物超过批次剩余额度");
                    }
                    std::ofstream png(output / "canvas.png", std::ios::binary);
                    png.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
                    png.close();
                    if (!png)
                    {
                        throw std::runtime_error("静态审阅图片无法写入");
                    }
                    StudioCanvas::publish(output, "view.json", result);
                    std::cout << "REVIEW_EXPORTED " << shot->frame.submitted << std::endl;
                    app->request_close();
                }
                catch (const std::exception &error)
                {
                    failure = error.what();
                    app->request_close();
                }
            }));
        auto                        sources         = [](const UiDocument &document)
        {
            std::vector<str> digests;
            for (auto &source : document.source_snapshots())
            {
                digests.push_back(source->digest);
            }
            return digests;
        };
        auto displayed = sources(frozen);
        std::cout << "PHASE wait-first-frame" << std::endl;
        bool announced = false;
        auto announce  = [&]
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
                      << (dark ? "  深色" : "  浅色")
                      << (editor ? (software ? "  软件画布（宿主无 GPU 后端）" : "  共享 GPU 画布") : "") << std::endl;
        };
        str                         refreshed;
        bool                        check = false;
        u64                         texture_frame {}, rendered_version {1}, applied_version {1};
        std::optional<ScreenshotId> software_capture;
        auto                        texture_update = take(app->updating.connect(
            [&]
            {
                if (!editor || !failure.empty() || !window.submitted_frames())
                {
                    return;
                }
                try
                {
                    std::optional<Screenshot> pixels;
                    if (software)
                    {
                        if (!software_capture)
                        {
                            if (window.submitted_frames() != texture_frame)
                            {
                                software_capture = take(window.request_screenshot());
                            }
                            return;
                        }
                        pixels = take(window.take_screenshot(*software_capture));
                        if (!pixels)
                        {
                            return;
                        }
                        software_capture.reset();
                    }
                    else if (window.submitted_frames() == texture_frame)
                    {
                        return;
                    }
                    if (!texture_frame)
                    {
                        std::cout << "PHASE export-first-texture" << std::endl;
                    }
                    std::optional<Gpu::SharedTexture> texture;
                    if (!software)
                    {
                        texture = take(export_canvas_texture(window));
                    }
                    const auto                        size = window.native_window()->size();
                    std::vector<ExternalSemanticNode> semantics;
                    for (const auto &node : window.semantics())
                    {
                        semantics.push_back({node.id, node.parent, node.role, node.name, node.value, node.bounds,
                                             node.enabled, node.focused, node.focusable, node.invokable,
                                             node.editable});
                    }
                    texture_frame = window.submitted_frames();
                    auto info     = texture ? texture->info : Gpu::SharedTextureInfo {};
                    if (pixels)
                    {
                        info.width         = pixels->pixels.width;
                        info.height        = pixels->pixels.height;
                        const auto    file = snapshot / ("pixels-" + std::to_string(texture_frame));
                        const auto   &data = pixels->pixels.pixels;
                        // File-backed shared pages are immutable after notification; the consumer removes this frame.
                        std::ofstream output(file, std::ios::binary);
                        output.seekp(std::streamoff(data.size() - 1));
                        output.put('\0');
                        output.close();
                        MappedFile mapped(Path {file.native()}, MappedFile::eReadWrite);
                        if (!mapped.is_opened())
                        {
                            throw std::runtime_error("无法映射软件画布");
                        }
                        std::memcpy(mapped.data(), data.data(), data.size());
                    }
                    StudioCanvas::publish(snapshot, "texture-" + std::to_string(texture_frame) + ".json",
                                          {
                                              {"version",      rendered_version                    },
                                              {"layout_exact", !software                           },
                                              {"texture",      info                                },
                                              {"size",         Point {float(size.x), float(size.y)}},
                                              {"caret",        window.external_text_input_area()   },
                                              {"semantics",    semantics                           }
                    });
                    std::cout << (software ? "PIXELS " : "TEXTURE ") << texture_frame << std::endl;
                    if (texture)
                    {
                        textures->send(*texture);
                    }
                    announce();
                }
                catch (const std::exception &error)
                {
                    fail(Error {ErrorKind::Io, "studio.gpu-canvas", 0, error.what()});
                }
            }));
        auto timer    = take(app->runtime().scheduler()->schedule_every(std::chrono::milliseconds(16),
                                                                        PeriodicPolicy::FixedRateSkip,
                                                                        app->runtime().main_executor(),
                                                                        [&]
                                                                        {
                                                                         if (editor)
                                                                         {
                                                                             editor->update();
                                                                         }
                                                                         if (fs::exists(snapshot / "update"))
                                                                         {
                                                                             check = true;
                                                                             window.request_redraw();
                                                                         }
                                                                        }));
        auto updating = take(app->updating.connect(
            [&]
            {
                // A failed periodic callback will never poll another command. Let Studio
                // retire this session and offer a restart instead of displaying a frozen frame.
                if (auto error = timer.terminal_error())
                {
                    failure = "预览更新失败：" + error->describe();
                    app->request_close();
                    return;
                }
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
                    bool patched   = false;
                    if (host.native_runtime && resources)
                    {
                        throw std::runtime_error("原生宿主资源配置已变化，请显式重启以重新创建隔离模型");
                    }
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
                        if (editor)
                        {
                            auto validated = candidate.instantiate(window, component, context.ui);
                            if (!validated)
                            {
                                throw std::runtime_error(validated.error().message);
                            }
                        }
                        auto property = editor ? editor->refresh_properties(candidate) : Result<bool> {false};
                        if (!property)
                        {
                            throw std::runtime_error(property.error().message);
                        }
                        patched = *property;
                        if (editor && editor->running() && !patched)
                        {
                            throw std::runtime_error("运行期间只能调整已有元素属性；结构或绑定变更请停止后预览");
                        }
                        Result<bool> result = patched ? Result<bool> {true} : Result<bool> {false};
                        if (!patched && host.native_runtime)
                        {
                            take(live->show(candidate, component, context.ui));
                            if (host.mounted)
                            {
                                take(host.mounted({*app, context.ui, settings, component, dark, editor_mode,
                                                   editor && editor->running(), candidate},
                                                  *live->component()));
                            }
                        }
                        else if (!patched)
                        {
                            result = live->refresh(candidate, component);
                        }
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
                    active_document = candidate;
                    if (editor && !patched)
                    {
                        editor->loaded(candidate);
                    }
                    displayed       = sources(candidate);
                    applied_version = generation;
                    refreshed       = retained ? (resources ? "资源已更新 · 已保留控件" : "已保留控件") : "已重新挂载";
                    window.request_redraw();
                }
                catch (const std::exception &error)
                {
                    str text = error.what();
                    std::ranges::replace(text, '\n', ' ');
                    if (editor)
                    {
                        page_error = take(live->component()->errors().connect(fail));
                        editor->loaded(active_document);
                        editor->notify("画面保留上一版本：" + text.substr(0, 512));
                    }
                    std::cout << "REJECT " << text.substr(0, 2048) << std::endl;
                }
            }));

        auto presented = take(window.presented.connect(
            [&](const FrameStatistics &)
            {
                if (!refreshed.empty())
                {
                    rendered_version = applied_version;
                    if (editor)
                    {
                        editor->presented_version(rendered_version);
                    }
                    std::cout << "SHOWN " << std::exchange(refreshed, {}) << std::endl;
                }
                if (!editor)
                {
                    announce();
                }
            }));

        take(app->run());
        timer.cancel();
        if (editor)
        {
            editor.reset();
            window.set_root({});
            context.ui   = {};
            edit_context = {};
            take(script->stop());
        }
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
