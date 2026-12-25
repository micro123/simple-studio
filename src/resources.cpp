#include "workbench.hpp"
#include "profile.hpp"
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <cstdlib>
#include <libsimple/core/utils/uuid.hpp>

namespace StudioProject
{
    namespace fs = std::filesystem;
    using namespace StudioUi;

    Workbench::ToolJob::~ToolJob()
    {
        completion.disconnect();
        if (scope)
        {
            scope->request_stop();
        }
    }

    void Workbench::
        start_tool(str title, std::function<Result<str>(StopToken)> job, std::function<void(Result<str>)> complete)
    {
        auto &tool = tool_job;
        if (tool.task)
        {
            note("请等待当前工具完成");
            return;
        }
        if (!tool.scope)
        {
            tool.scope = take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 1}));
        }
        auto started = tool.scope->submit(
            [job = std::move(job)](TaskContext &ctx)
            {
                return job(ctx.stop.stop_token());
            });
        if (!started)
        {
            note(started.error().message);
            return;
        }
        tool.task = std::move(*started);
        note("正在执行    " + title);
        tool.completion = take(tool.task->connect_completion(app.runtime().main_executor()->post_target(),
                                                             {.run =
                                                                  [this, complete = std::move(complete)]
                                                              {
                                                                  auto result = tool_job.task->take_result();
                                                                  tool_job.task.reset();
                                                                  tool_job.completion.disconnect();
                                                                  if (complete)
                                                                  {
                                                                      complete(std::move(result));
                                                                      return;
                                                                  }
                                                                  if (result && inspecting)
                                                                  {
                                                                      inspected.reset();
                                                                  }
                                                                  note(result ? *result : result.error().message);
                                                              },
                                                              .reject = [](Error) {}}));
    }

    void Workbench::compile_translations()
    {
        auto       compiler   = std::getenv("STUDIO_I18N");
        const auto executable = take(current_module_path());
        auto       tool       = compiler ? Path {fs::absolute(compiler).native()}
                                         : executable.parent() / ("simple-i18n" + executable.extension());
        start_tool(
            "编译翻译",
            [directory = root, page = entry, tool](StopToken stop) -> Result<str>
            {
                using namespace StudioProfile;
                auto config = StudioProfile::read(directory, page);
                if (!config)
                {
                    return std::unexpected(config.error());
                }
                if (!config->contains("translation_project") || !config->contains("definitions") ||
                    !config->contains("language") || !config->at("language").is_string())
                {
                    return invalid("预览配置需要 translation_project、definitions 和 language");
                }
                auto output = compiled_path(page);
                if (config->contains("catalog") && config->at("catalog").get<fs::path>() != output)
                {
                    return invalid("请移除固定 catalog 后再使用项目编译");
                }
                auto project = local(directory, config->at("translation_project").get<fs::path>());
                if (!project)
                {
                    return invalid("找不到翻译工程    " + config->at("translation_project").get<str>());
                }
                auto base = definitions(directory, *config);
                if (!base)
                {
                    return std::unexpected(base.error());
                }
                auto              locale = config->at("language").get<str>();
                auto              temp   = fs::temp_directory_path() / ("studio-catalog-" + Guid {}.to_string());
                SubProcessOptions options;
                options.executable = tool;
                options.arguments  = {"compile",       "--strict", "--project",
                                      project->path(), "--out",    Path {temp.native()}.path()};
                auto build =
                    run_tool(std::move(options), "翻译    " + config->at("translation_project").get<str>(), stop);
                if (!build)
                {
                    return std::unexpected(build.error());
                }
                auto relative = fs::path("catalogs") / (*base)->domain() / (locale + ".json");
                auto file     = local(temp, relative);
                auto compiled = file ? read_ui_source_file(*file)
                                     : Result<UiSourceFile> {invalid("编译结果缺少 " + relative.generic_string())};
                std::error_code ec;
                fs::remove_all(temp, ec);
                if (!compiled)
                {
                    return std::unexpected(compiled.error());
                }
                auto &text    = compiled->text;
                auto  catalog = I18n::load_catalog(std::as_bytes(std::span(text)), **base);
                if (!catalog)
                {
                    return std::unexpected(catalog.error());
                }
                auto dest = directory / output;
                fs::create_directories(dest.parent_path(), ec);
                if (ec || fs::canonical(dest.parent_path(), ec) != dest.parent_path())
                {
                    return invalid("无法建立项目内翻译输出目录");
                }
                auto writer = AtomicFileWriter::create(Path {dest.native()});
                if (!writer)
                {
                    return std::unexpected(writer.error());
                }
                auto written = writer->write({reinterpret_cast<const u8 *>(text.data()), text.size()});
                if (!written)
                {
                    return std::unexpected(written.error());
                }
                auto published = writer->commit();
                if (!published.succeeded())
                {
                    return std::unexpected(*published.error);
                }
                return "翻译已编译    " + locale + "    F7 / F10 重新预览";
            });
    }

    void Workbench::browse_resources()
    {
        if (!active || window.has_text_composition())
        {
            return;
        }
        auto                           entries = inspect(index);
        std::vector<PaletteCommand>    commands;
        std::vector<Position>          targets;
        std::set<std::pair<Kind, str>> seen;
        for (auto &field : entries.rows)
        {
            if (field.kind != Kind::Translation && field.kind != Kind::Resource)
            {
                continue;
            }
            auto key = field.kind == Kind::Translation ? field.title : field.key;
            if (!seen.emplace(field.kind, key).second)
            {
                continue;
            }
            auto result = lookup(index, field, root, preview_dark, preview_language, dark);
            str  detail = result ? (field.kind == Kind::Resource ? result->text : result->caption)
                                 : "待核对    " + result.error().message;
            auto label  = (field.kind == Kind::Translation ? "译文    " : "资源    ") + key;
            if (label.size() > 4096 || detail.size() > 4096)
            {
                continue;
            }
            commands.push_back({std::to_string(targets.size()), label, detail});
            targets.push_back(field.site);
            if (targets.size() == 4096)
            {
                break;
            }
        }
        if (commands.empty())
        {
            note("未发现资源或翻译引用");
            return;
        }
        auto count = commands.size();
        take(palette->set_source(
            [commands = std::move(commands)]
            {
                return commands;
            },
            [this, targets = std::move(targets)](const str &key) -> Status
            {
                pending.push_back(
                    [this, site = targets.at(std::stoul(key))]
                    {
                        if (designing)
                        {
                            toggle_design();
                        }
                        open(site.file, site.range, true);
                        if (!inspecting || !properties->visible())
                        {
                            toggle_panel("properties");
                        }
                        sync_properties(true);
                    });
                return {};
            }));
        take(palette_title->set_text("资源与译文    ·    输入名称或译文定位引用"));
        take(palette->set_query(""));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note(std::format("资源与译文    {} 项", count));
    }
} // namespace StudioProject
