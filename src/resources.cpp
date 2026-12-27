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

    void Workbench::rename_resource(fs::path theme, str key, str replacement)
    {
        using namespace StudioProfile;
        auto catalog = read_theme(root, theme);
        if (!catalog)
        {
            note(catalog.error().message);
            return;
        }
        std::set<fs::path> pages {entry};
        if (catalog->contains("pages"))
        {
            const auto &listed = catalog->at("pages");
            if (!listed.is_array() || !std::ranges::all_of(listed,
                                                           [](const Json &page)
                                                           {
                                                               return page.is_string();
                                                           }))
            {
                note("主题页索引无效");
                return;
            }
            for (const auto &page : listed)
            {
                pages.insert(page.get<fs::path>());
            }
        }
        auto shadows = [&](const Json &dict)
        {
            return dict.contains(key) || dict.contains(replacement);
        };
        std::map<str, size_t> indexed;
        for (size_t id = 0; id < index.files.size(); ++id)
        {
            indexed.emplace(index.files[id].name, id);
        }
        str               theme_name = Path {theme.native()}.path();
        std::set<str>     targets {theme_name};
        std::vector<File> additional;
        for (const auto &page : pages)
        {
            auto other = StudioProject::read(root, page);
            if (!other)
            {
                note("无法核对引用页    " + Path {page.native()}.path());
                return;
            }
            auto config = StudioProfile::read(root, page);
            if (!config || (config->contains("theme") && config->at("theme").get<fs::path>() != theme))
            {
                note("请核对页面主题配置    " + other->files.front().name);
                return;
            }
            if ((config->contains("resources") && shadows(config->at("resources"))) ||
                (config->contains("languages") && std::ranges::any_of(config->at("languages"), shadows)))
            {
                note("页面资源或译文存在同名键    " + other->files.front().name);
                return;
            }
            // Imported symbol positions are local to this page's index.
            auto                first = additional.size();
            std::vector<size_t> ids;
            for (auto &file : other->files)
            {
                for (const auto &[path, symbol] : file.imports)
                {
                    if (!symbol.target)
                    {
                        note("无法核对导入    " + file.name + "    " + path);
                        return;
                    }
                }
                targets.insert(file.name);
                auto [it, inserted] = indexed.emplace(file.name, index.files.size() + additional.size());
                ids.push_back(it->second);
                if (inserted)
                {
                    additional.push_back(std::move(file));
                }
            }
            for (size_t id = first; id < additional.size(); ++id)
            {
                for (auto &[_, symbol] : additional[id].imports)
                {
                    symbol.target->file = ids.at(symbol.target->file);
                }
            }
        }
        std::map<str, std::vector<UiSourceReplacement>> edits;
        for (const auto &name : targets)
        {
            auto path = local(root, fs::u8path(name));
            if (!path)
            {
                note(path.error().message);
                return;
            }
            auto source = NativeDesigner::SourceFile::open(*path);
            if (!source)
            {
                note(source.error().message);
                return;
            }
            const auto &doc   = *source->document();
            auto        found = std::ranges::find(index.files, name, &File::name);
            if (found != index.files.end() && !found->reopen &&
                (found->session.document()->dirty() || found->session.document()->text() != doc.text()))
            {
                note("请先保存或重载    " + name);
                return;
            }
            auto replace_key = [&](UiSourceRange range)
            {
                edits[name].push_back(
                    {range, doc.text().substr(range.begin, range.end - range.begin), Json(replacement).dump()});
            };
            if (name == theme_name)
            {
                auto current = parse_object(doc.text());
                if (!current || *current != *catalog)
                {
                    note("主题已变化");
                    return;
                }
                const auto tokens = doc.tokens();
                for (auto group : {"light", "dark", "assets"})
                {
                    auto &dict = current->at(group);
                    if (dict.contains(replacement))
                    {
                        note("资源键已存在");
                        return;
                    }
                    if (!dict.contains(key))
                    {
                        continue;
                    }
                    auto count = edits[name].size();
                    for (const auto &token : tokens)
                    {
                        if (token.kind != UiSourceTokenKind::String || token.range.begin < dict.start_pos() ||
                            token.range.end > dict.end_pos())
                        {
                            continue;
                        }
                        auto pos = doc.text().find_first_not_of(" \t\r\n", token.range.end);
                        if (pos != str::npos && doc.text()[pos] == ':' &&
                            Json::parse(doc.text().substr(token.range.begin, token.range.end - token.range.begin),
                                        nullptr,
                                        false) == key)
                        {
                            replace_key(token.range);
                            break;
                        }
                    }
                    if (edits[name].size() == count)
                    {
                        note("无法定位主题键");
                        return;
                    }
                }
            }
            else
            {
                if (!doc.snapshot())
                {
                    note("请先修复页面    " + name);
                    return;
                }
                for (auto &use : resource_uses(doc))
                {
                    if (use.key == key)
                    {
                        replace_key(use.literal);
                    }
                }
            }
        }
        if (!edits.contains(theme_name))
        {
            note("无法定位主题键");
            return;
        }
        if (!additional.empty())
        {
            for (auto &file : additional)
            {
                index.files.push_back(std::move(file));
            }
            index.rebuild();
            refresh_files();
        }
        select_view(false, false);
        std::vector<size_t> opened;
        for (auto &[name, changes] : edits)
        {
            open_local(name);
            if (!active || index.files[*active].name != name)
            {
                note("未打开目标    " + name);
                return;
            }
            opened.push_back(*active);
        }
        size_t applied = 0;
        for (auto id : opened)
        {
            auto &file = index.files[id];
            auto &doc  = *file.session.document();
            if (auto status = doc.apply(doc.revision(), edits.at(file.name)); !status)
            {
                for (size_t n = 0; n < applied; ++n)
                {
                    (void)index.files[opened[n]].session.document()->undo();
                }
                note(status.error().message);
                return;
            }
            ++applied;
        }
        for (auto id : opened)
        {
            take(tabs.at(id).editor->synchronize_document());
        }
        edited = true;
        window.invalidate_close_approval();
        note(std::format("已生成 {} 份资源草稿，请逐一核对保存", edits.size()));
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
