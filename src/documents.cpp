#include "workbench.hpp"
#include "profile.hpp"
#include "project_files.hpp"
#include <libsimple/core/encoding/utf8.hpp>
#include <fstream>
#include <algorithm>
#include <sstream>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;

    static bool picture(const str &name)
    {
        return name.ends_with(".png") || name.ends_with(".jpg") || name.ends_with(".jpeg") || name.ends_with(".gif") ||
               name.ends_with(".bmp") || name.ends_with(".ico") || name.ends_with(".webp");
    }

    static bool document_name(const str &name)
    {
        static constexpr std::string_view extensions[] = {
            ".gui", ".py", ".lua", ".cpp",   ".cc",   ".c",   ".h",    ".hpp", ".json", ".xml", ".po",  ".pot",
            ".txt", ".md", ".svg", ".cmake", ".yaml", ".yml", ".toml", ".ini", ".csv",  ".js",  ".css", ".html"};
        return picture(name) || std::ranges::any_of(extensions,
                                                    [&](auto suffix)
                                                    {
                                                        return name.ends_with(suffix);
                                                    });
    }

    std::vector<str> Workbench::project_documents() const
    {
        std::vector<str> names;
        if (root.empty())
        {
            return names;
        }
        for (auto &file : index.files)
        {
            if (file.present())
            {
                names.push_back(file.name);
            }
        }
        std::error_code ec;
        std::set<str>   extra;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             it != end && !ec; it.increment(ec))
        {
            auto filename = it->path().filename();
            if (it->is_directory(ec))
            {
                if (it.depth() >= 12 || filename.native().starts_with(fs::path(".").native()) ||
                    filename.native().starts_with(fs::path("build-").native()) || filename == "__pycache__" ||
                    filename == "node_modules" || filename == "build" || it->is_symlink(ec))
                {
                    it.disable_recursion_pending();
                }
                continue;
            }
            auto name = project_path(it->path().lexically_relative(root));
            if (document_name(name) && it->is_regular_file(ec) && !it->is_symlink(ec) &&
                !std::ranges::contains(names, name))
            {
                extra.insert(name);
            }
            if (extra.size() + names.size() >= 4096)
            {
                break;
            }
        }
        names.insert(names.end(), extra.begin(), extra.end());
        std::ranges::sort(names);
        return names;
    }

    str Workbench::project_file(TreeNodeId node) const
    {
        return project_tree ? project_tree->path(node) : str {};
    }

    void Workbench::select_project_file(str name, bool reveal)
    {
        project_selection = std::move(name);
        project_reveal    = reveal;
        if (reveal)
        {
            for (auto parent = fs::u8path(*project_selection).parent_path(); !parent.empty();
                 parent      = parent.parent_path())
            {
                project_expanding.insert(project_path(parent) + "/");
            }
        }
        sync_project_files();
    }

    void Workbench::sync_project_files()
    {
        if (!project_tree)
        {
            return;
        }
        for (auto it = project_expanding.begin(); it != project_expanding.end();)
        {
            auto node = project_tree->ids.find(*it);
            if (node == project_tree->ids.end() || !project_tree->labels.contains(*it))
            {
                it = project_expanding.erase(it);
            }
            else if (files->node_rank(node->second))
            {
                take(files->expand(node->second));
                it = project_expanding.erase(it);
            }
            else
            {
                ++it;
            }
        }
        if (project_selection)
        {
            const auto node = project_tree->ids.find(*project_selection);
            if (node == project_tree->ids.end() || !project_tree->labels.contains(*project_selection))
            {
                project_selection.reset();
            }
            else if (auto rank = files->node_rank(node->second))
            {
                take(files->set_selected_node(node->second));
                if (project_reveal)
                {
                    take(files->scroll_to(*rank > 2 ? *rank - 2 : 0));
                }
                project_selection.reset();
            }
        }
    }

    void Workbench::refresh_files()
    {
        project_files = project_documents();
        if (!project_tree)
        {
            project_tree = std::make_shared<ProjectFileTree>();
        }
        std::map<str, str> labels;
        for (const auto &name : project_files)
        {
            const auto file = std::ranges::find(index.files, name, &File::name);
            const bool warning =
                file != index.files.end() && ((file->page() && file->session.document()->error().has_value()) ||
                                              std::ranges::any_of(file->symbols,
                                                                  [](const Symbol &symbol)
                                                                  {
                                                                      return !symbol.problem.empty();
                                                                  }));
            const auto path = fs::u8path(name);
            labels[name]    = (warning ? "\ue613  " : "\ue611  ") + Path {path.filename().native()}.path();
            for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path())
            {
                labels[project_path(parent) + "/"] = "\ue60e  " + Path {parent.filename().native()}.path();
            }
        }
        if (!project_tree->snapshot || project_tree->labels != labels)
        {
            auto       selected = files->selected_node();
            const auto previous = selected ? project_tree->path(*selected) : str {};
            for (const auto &[path, id] : project_tree->ids)
            {
                if (path.ends_with('/') && files->child_rank(id, 0))
                {
                    project_expanding.insert(path);
                }
            }
            project_tree->publish(std::move(labels));
            take(files->set_source(take(make_tree_view(project_tree))));
            if (!previous.empty())
            {
                select_project_file(previous);
            }
        }
        take(summary->set_text(std::format("{} 个文件    {} 个组件    {} 处待核对", project_files.size(),
                                           index.components, index.problems.size())));
        sync_project_files();
    }

    void Workbench::open_local(str name, str member)
    {
        auto found = std::ranges::find(index.files, name, &File::name);
        if (found == index.files.end())
        {
            if (!document_name(name))
            {
                return;
            }
            if (extraction && index.files.back().page() && !index.files.back().session.path())
            {
                note("请先保存或撤销组件提取");
                return;
            }
            auto path = StudioProfile::local(root, fs::u8path(name));
            if (!path)
            {
                note(path.error().message);
                return;
            }
            std::optional<Index> imported;
            if (name.ends_with(".gui"))
            {
                auto next = read(root, fs::u8path(name));
                if (next)
                {
                    imported = std::move(*next);
                }
            }
            if (picture(name))
            {
                auto empty = take(UiSourceBuffer::create("", name));
                index.files.push_back({name, NativeDesigner::SourceFile(std::move(empty)), {}, {}, true});
            }
            else if (imported)
            {
                const auto          first_new = index.files.size();
                std::vector<size_t> remap;
                for (auto &file : imported->files)
                {
                    auto existing = std::ranges::find(index.files, file.name, &File::name);
                    remap.push_back(existing - index.files.begin());
                    if (existing == index.files.end())
                    {
                        index.files.push_back(std::move(file));
                    }
                }
                for (auto id : remap)
                {
                    if (id < first_new)
                    {
                        continue;
                    }
                    for (auto &[path, symbol] : index.files[id].imports)
                    {
                        if (symbol.target)
                        {
                            symbol.target->file = remap.at(symbol.target->file);
                        }
                    }
                }
                index.rebuild();
            }
            else
            {
                auto session = NativeDesigner::SourceFile::open(*path);
                if (!session)
                {
                    note(session.error().message);
                    return;
                }
                index.files.push_back({name, std::move(*session)});
            }
            refresh_files();
            found = std::ranges::find(index.files, name, &File::name);
        }
        size_t id = found - index.files.begin();
        if (!member.empty() && active)
        {
            auto &editor = *tabs.at(*active).editor;
            history.push_back({
                {*active, {}},
                index.files[*active].session.document()->revision(),
                editor.buffer().selection(),
                editor.text_scroll()
            });
        }
        open(id, {}, true);
        if (active != id)
        {
            return;
        }
        if (!member.empty())
        {
            auto symbol = std::ranges::find(found->symbols, member, &Symbol::title);
            if (symbol == found->symbols.end())
            {
                note("未找到脚本方法    " + member);
            }
            else
            {
                open(id, symbol->range, true);
            }
        }
    }

    void Workbench::close_group(bool right)
    {
        if (!active)
        {
            return;
        }
        using namespace Docking;
        std::vector<size_t> ids;
        if (right)
        {
            auto collect = [&](auto &&self, const LayoutNode &node) -> void
            {
                if (auto *group = std::get_if<TabGroup>(&node.value))
                {
                    bool after = false;
                    for (auto &key : group->panes)
                    {
                        if (key == tabs.at(*active).item->key())
                        {
                            after = true;
                        }
                        else if (after)
                        {
                            for (auto &[id, tab] : tabs)
                            {
                                if (tab.item->key() == key)
                                {
                                    ids.push_back(id);
                                }
                            }
                        }
                    }
                }
                else
                {
                    for (auto &child : std::get<LayoutSplit>(node.value).children)
                    {
                        self(self, child);
                    }
                }
            };
            collect(collect, *dock->layout_model().root);
        }
        else
        {
            for (auto &[id, tab] : tabs)
            {
                ids.push_back(id);
            }
        }
        close_documents(std::move(ids));
    }

    void Workbench::close_documents(std::vector<size_t> ids, std::function<void()> completed)
    {
        if (documents->busy() || close_batch)
        {
            note("文档操作尚未结束，请稍候");
            return;
        }
        close_queue.assign(ids.begin(), ids.end());
        batch_closed = batch_kept = 0;
        close_batch               = true;
        after_close_batch         = std::move(completed);
        advance_close_batch();
    }

    void Workbench::advance_close_batch()
    {
        if (!close_batch || documents->busy())
        {
            return;
        }
        while (!close_queue.empty())
        {
            auto id = close_queue.front();
            close_queue.pop_front();
            if (!tabs.contains(id))
            {
                continue;
            }
            if (tabs.at(id).pinned || index.files[id].session.document()->dirty())
            {
                ++batch_kept;
                continue;
            }
            auto requested = documents->request_close(tabs.at(id).key);
            if (requested)
            {
                return;
            }
            ++batch_kept;
        }
        close_batch = false;
        note(std::format("关闭 {} 项，保留固定、未保存或未能关闭文档 {} 项", batch_closed, batch_kept));
        schedule_checkpoint();
        auto completed = std::exchange(after_close_batch, {});
        if (completed)
        {
            completed();
        }
    }

    void Workbench::disk_changes(bool reload)
    {
        if (!active || window.has_text_composition())
        {
            return;
        }
        auto  id   = *active;
        auto &file = index.files[id];
        if (file.image)
        {
            take(tabs.at(id).image->reload());
            return;
        }
        if (!file.session.path())
        {
            note("当前文档尚未创建");
            return;
        }
        auto path = StudioProfile::local(root, fs::u8path(file.name));
        if (!path)
        {
            note(path.error().message);
            return;
        }
        auto next = NativeDesigner::SourceFile::open(*path);
        if (!next)
        {
            note(next.error().message);
            return;
        }
        auto &tab = tabs.at(id);
        auto &doc = *file.session.document();
        if (reload)
        {
            if (doc.dirty())
            {
                note("保留草稿。请先关闭并确认放弃修改，或查看磁盘差异");
                return;
            }
            if (file.page() && next->document()->error())
            {
                note(next->document()->error()->message);
                return;
            }
            auto selected = tab.editor->buffer().selection();
            auto scroll   = tab.editor->text_scroll();
            take(tab.editor->set_document_source(next->document()));
            file.session = std::move(*next);
            (void)tab.editor->select(selected);
            tab.editor->set_text_scroll(scroll);
            mark_baseline(id);
            design_file.reset();
            inspected.reset();
            index.rebuild();
            outline_for(id);
            refresh_files();
            update_buttons();
            preview_changed();
            note("已重载    " + file.name);
            return;
        }
        std::istringstream          left(doc.view()), right(next->document()->view());
        str                         a, b;
        std::vector<PaletteCommand> rows;
        for (size_t line = 1; rows.size() < 512; ++line)
        {
            bool have_a = bool(std::getline(left, a)), have_b = bool(std::getline(right, b));
            if (!have_a && !have_b)
            {
                break;
            }
            if (have_a == have_b && a == b)
            {
                continue;
            }
            auto clip = [](str s)
            {
                std::ranges::replace(s, '\t', ' ');
                if (s.size() > 1000)
                {
                    size_t n = 1000;
                    while ((s[n] & 0xc0) == 0x80)
                    {
                        --n;
                    }
                    s.resize(n);
                    s += "…";
                }
                return s;
            };
            rows.push_back({std::to_string(line), std::format("{}    编辑器    {}", line, have_a ? clip(a) : "∅"),
                            "磁盘    " + (have_b ? clip(b) : "∅")});
        }
        if (rows.empty())
        {
            note(doc.text() == next->document()->text() ? "当前文档与磁盘一致" : "仅换行或文件标记不同");
            return;
        }
        take(palette->set_source(
            [rows = std::move(rows)]
            {
                return rows;
            },
            [this, id](const str &key) -> Status
            {
                pending.push_back(
                    [this, id, line = std::stoull(key)]
                    {
                        auto  &text  = index.files[id].session.document()->text();
                        size_t start = 0;
                        for (size_t n = 1; n < line; ++n)
                        {
                            auto end = text.find('\n', start);
                            if (end == str::npos)
                            {
                                start = text.size();
                                break;
                            }
                            start = end + 1;
                        }
                        open(id, UiSourceRange {start, std::min(text.find_first_of("\r\n", start), text.size())}, true);
                    });
                return {};
            }));
        take(palette_title->set_text("磁盘差异    ·    同行对照，前 512 处，Enter 定位"));
        take(palette->set_query(""));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note("磁盘差异    保留编辑器内容");
    }

    using namespace std::chrono_literals;

    void Workbench::locate_issue(const Issue &issue)
    {
        auto file = std::ranges::find(index.files, issue.name, &File::name);
        if (file == index.files.end() || file->session.document() != issue.document ||
            issue.document->revision() != issue.version)
        {
            note("诊断已过期，请重新检查");
            return;
        }
        const auto &text  = issue.document->text();
        size_t      start = 0;
        for (size_t row = 1; row < issue.line; ++row)
        {
            auto end = text.find('\n', start);
            if (end == str::npos)
            {
                note("行号超出当前文档");
                return;
            }
            start = end + 1;
        }
        const auto id = size_t(file - index.files.begin());
        open(id, {}, true);
        if (!tabs.contains(id))
        {
            return;
        }
        auto located = documents->navigate({
            tabs.at(id).key,
            issue.version,
            WorkbenchTextLocation {start, std::min(text.size(), text.find_first_of("\r\n", start))},
            {}
        });
        note(located ? issue.message.substr(0, issue.message.find('\n')) : located.error().message);
    }

    std::vector<Workbench::Issue> Workbench::current_issues() const
    {
        auto items = issues;
        std::erase_if(items,
                      [&](auto &item)
                      {
                          auto file = std::ranges::find(index.files, item.name, &File::name);
                          return file == index.files.end() || file->session.document() != item.document ||
                                 item.document->revision() != item.version;
                      });
        for (auto &file : index.files)
        {
            if (!file.page())
            {
                continue;
            }
            auto doc = file.session.document();
            if (auto error = doc->error())
            {
                auto where = ui_error_location(*error);
                items.push_back({"语法", file.name, error->message, where ? where->line : 1, doc, doc->revision()});
            }
            for (auto &symbol : file.symbols)
            {
                if (!symbol.problem.empty())
                {
                    auto line = 1 + std::count(doc->text().begin(), doc->text().begin() + symbol.range.begin, '\n');
                    items.push_back(
                        {"页面", file.name, symbol.problem, static_cast<size_t>(line), doc, doc->revision()});
                }
            }
        }
        return items;
    }

    void Workbench::show_issues()
    {
        auto items = current_issues();
        if (items.empty())
        {
            note("没有当前版本的问题");
            return;
        }
        std::vector<PaletteCommand> rows;
        for (auto &item : items)
        {
            rows.push_back({std::to_string(rows.size()),
                            std::format("{}    {}:{}    v{}", item.category, item.name, item.line, item.version),
                            item.message});
        }
        take(palette->set_source(
            [rows = std::move(rows)]
            {
                return rows;
            },
            [this, items = std::move(items)](const str &key) -> Status
            {
                pending.push_back(
                    [this, item = items.at(std::stoull(key))]
                    {
                        locate_issue(item);
                    });
                return {};
            }));
        take(palette_title->set_text("项目问题    ·    按文件或消息筛选，Enter 定位"));
        take(palette->set_query(""));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note("项目问题列表");
    }

    void Workbench::show_console()
    {
        if (entry.empty())
        {
            note("请先打开项目");
            return;
        }
        if (designing)
        {
            select_view(false, false);
        }
        if (!console.output)
        {
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key("console"));
            take(pane->set_header("构建、输出与动作调试"));
            auto *panel = add<Container>(*pane, {.padding = 8, .gap = 6}, Flow::Column);
            auto *tools = add<Container>(*panel, {.height = 32, .gap = 5}, Flow::Row);
            for (str action : {"检查", "构建", "调试", "单步", "继续", "停止", "问题"})
            {
                auto *b       = add<Button>(*tools, {.min_width = 0, .padding = 2, .flex = 1}, action);
                auto  caption = std::make_unique<TextBlock>(action);
                caption->set_center_ink(true);
                take(caption->set_layout(
                    {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
                take(caption->set_hit_test_visible(false));
                take(b->set_content(std::move(caption)));
                take(apply_fluent_button(*b, colors, action == "调试"));
                take(links.add(b->clicked.connect(
                    [this, action]
                    {
                        pending.push_back(
                            [this, action]
                            {
                                console_action(action);
                            });
                    })));
            }
            auto *row = add<Container>(*panel, {.height = 30, .gap = 6}, Flow::Row);
            label(*row, "动作  行号  参数 | 监视", colors.secondary_text, 13, 400,
                  {.vertical_alignment = Alignment::Center});
            console.command = add<TextBox>(*row, {.padding = 4, .flex = 1});
            take(console.command->set_style({.background = colors.canvas, .border = colors.border, .border_width = 1}));
            console.command->set_semantics("动作、断点行与参数", Role::TextBox);
            console.output = add<TextArea>(*panel, {.padding = 6, .flex = 1});
            take(console.output->set_read_only(true));
            take(console.output->set_style({.background = colors.canvas, .font_size = 14}));
            take(console.output->set_text(
                "检查或构建已保存的工程。Python / Lua 同步动作，例如 add 36,38 [] | "
                "self.draft。0 停在入口。单步进入，Ctrl+F11 越过。\n输入控件名后按 Ctrl+Shift+F10 运行取样。"));
            take(workspace->register_item(std::move(pane)));
            take(output_ask->attach_to(*console.output));
            auto moved = workspace->move("main", {"console"}, "main",
                                         {.group = "editors", .side = Docking::Side::Bottom}, workspace->revision());
            if (!moved)
            {
                note(moved.error().message);
            }
        }
        take(workspace->show("console"));
        take(dock->select("console"));
        window.focus(console.command->id());
        note("构建、输出与动作调试");
    }

    void Workbench::console_action(str action)
    {
        auto &c = console;
        if (action == "问题")
        {
            show_issues();
            return;
        }
        if (action == "停止")
        {
            if (!c.process)
            {
                note("没有运行中的调试动作");
                return;
            }
            c.timer.cancel();
            c.process.reset();
            c.paused = false;
            note("动作调试已停止");
            return;
        }
        if (action == "单步" || action == "继续" || action == "越过")
        {
            if (!c.paused)
            {
                note("当前没有暂停的动作");
                return;
            }
            str  command = action == "单步" ? "step\n" : action == "越过" ? "next\n" : "continue\n";
            auto sent    = c.process->write_stdin({reinterpret_cast<const u8 *>(command.data()), command.size()},
                                                  SteadyClock::now() + 100ms);
            if (!sent)
            {
                note(sent.error().message);
                return;
            }
            c.paused = false;
            note("动作执行中");
            return;
        }
        if (c.process || tool_job.task)
        {
            note("请先结束当前任务");
            return;
        }
        for (auto &file : index.files)
        {
            if (file.session.document()->dirty())
            {
                note("请先保存    " + file.name);
                return;
            }
        }
        c.inputs.clear();
        for (auto &name : project_documents())
        {
            std::error_code ec;
            c.inputs[name] = fs::last_write_time(root / fs::u8path(name), ec);
        }
        std::erase_if(issues,
                      [&](const Issue &item)
                      {
                          return item.category == action;
                      });
        if (action == "检查" || action == "构建" || action == "运行取样")
        {
            auto cmd = project_command({action == "检查"       ? "check"
                                        : action == "运行取样" ? "diagnose"
                                                               : "build",
                                        Path {root.native()}.path(), "--diagnostics"});
            if (action == "运行取样")
            {
                cmd.arguments.insert(cmd.arguments.end(), {"--inspect-control", c.command->buffer().text()});
            }
            take(c.output->set_text("正在执行    " + action));
            start_tool(
                action,
                [cmd = std::move(cmd), action](StopToken stop) mutable
                {
                    return run_tool(std::move(cmd), action, stop);
                },
                [this, action](Result<str> result)
                {
                    bool located = false;
                    auto summary = action + (result ? "完成" : "失败");
                    str  text    = result ? *result : result.error().message;
                    if (!is_valid_utf8(text))
                    {
                        text = "输出编码无效";
                    }
                    if (auto begin = text.find("STUDIO_BUILD "); !result && begin != str::npos)
                    {
                        begin += 13;
                        auto details = nlohmann::json::parse(text.substr(begin, text.find(" END_BUILD", begin) - begin),
                                                             nullptr, false);
                        if (details.is_array() && details.size() == 3 && details[0].is_string() &&
                            details[1].is_number_unsigned() && details[2].is_string())
                        {
                            auto name = details[0].get<str>();
                            auto line = details[1].get<size_t>();
                            text      = details[2].get<str>();
                            located   = true;
                            summary += std::format("    {}:{}", name, line);
                            pending.push_back(
                                [this, name, line, summary, action, text]
                                {
                                    report_issue(action, name, line, summary + "\n" + text);
                                });
                        }
                    }
                    take(console.output->set_text(summary + "\n" + text));
                    if (!located)
                    {
                        note(summary);
                    }
                });
            return;
        }
        std::istringstream request(c.command->buffer().text());
        str                member, line = "0", args;
        request >> member;
        if (request >> line)
        {
            std::getline(request, args);
        }
        str  watches;
        auto watch = args.rfind('|');
        if (watch != str::npos && args.find(']', watch) == str::npos)
        {
            watches = args.substr(watch + 1);
            std::erase(watches, ' ');
            args.resize(watch);
            if (args.find_first_not_of(" ") == str::npos)
            {
                args.clear();
            }
        }
        auto values = nlohmann::json::parse(args.empty() ? "[]" : args, nullptr, false);
        if (member.empty() || line.find_first_not_of("0123456789,") != str::npos || !values.is_array())
        {
            note("请填写动作名、断点行及 JSON 参数数组");
            return;
        }
        auto cfg = StudioProfile::local(root, "app.json");
        if (!cfg)
        {
            note(cfg.error().message);
            return;
        }
        auto app_config = nlohmann::json::parse(std::ifstream(root / "app.json"), nullptr, false);
        if (!app_config.contains("script") || !app_config["script"].contains("entry") ||
            !app_config["script"]["entry"].is_string())
        {
            note("缺少脚本入口");
            return;
        }
        c.source = app_config["script"]["entry"].get<str>();
        if ((!c.source.ends_with(".py") && !c.source.ends_with(".lua")) ||
            !StudioProfile::local(root, fs::u8path(c.source)))
        {
            note("动作调试需要项目内 Python 或 Lua 入口");
            return;
        }
        auto options = project_command({});
        if (options.arguments.empty())
        {
            return;
        }
        options.arguments.back() = (Path {options.arguments.back()}.parent() / "debug_action.py").path();
        options.arguments.insert(options.arguments.end(),
                                 {Path {root.native()}.path(), member, line, values.dump(), watches});
        options.stdin_mode = options.stdout_mode = options.stderr_mode = SubProcessStreamMode::Pipe;
        c.process                                                      = std::make_unique<SubProcess>();
        if (auto started = c.process->start(std::move(options)); !started)
        {
            note(started.error().message);
            c.process.reset();
            return;
        }
        c.errors.clear();
        c.buffer.clear();
        c.paused = false;
        take(c.output->set_text("正在调试    " + member));
        c.timer = take(app.runtime().scheduler()->schedule_every(80ms, PeriodicPolicy::FixedRateSkip,
                                                                 app.runtime().main_executor(),
                                                                 [this]
                                                                 {
                                                                     poll_debug();
                                                                 }));
    }

    void Workbench::report_issue(str category, str source, size_t line, str message)
    {
        auto            name  = project_path(fs::u8path(source));
        auto            stamp = console.inputs.find(name);
        std::error_code ec;
        if (stamp == console.inputs.end() || stamp->second != fs::last_write_time(root / fs::u8path(name), ec))
        {
            note("磁盘版本已变，忽略旧诊断    " + name);
            return;
        }
        open_local(name);
        if (!active || index.files[*active].name != name)
        {
            return;
        }
        auto doc = index.files[*active].session.document();
        if (doc->dirty())
        {
            note("文档已修改，保留选区");
            return;
        }
        Issue issue {category, name, message, line, doc, doc->revision()};
        if (category != "暂停")
        {
            issues.push_back(issue);
        }
        pending.push_back(
            [this, issue]
            {
                locate_issue(issue);
            });
        window.request_redraw();
    }

    void Workbench::open_line(const str &source, size_t line, const str &summary)
    {
        const auto name = project_path(fs::u8path(source));
        open_local(name);
        if (!active || index.files[*active].name != name)
        {
            return;
        }
        auto &doc = *index.files[*active].session.document();
        if (doc.dirty())
        {
            note("文档已修改，保留选区");
            return;
        }
        const Issue issue {"来源", name, summary, line, index.files[*active].session.document(), doc.revision()};
        // The owned diagnostic path performs the byte conversion and versioned navigation once.
        pending.push_back(
            [this, issue]
            {
                locate_issue(issue);
            });
    }

    void Workbench::poll_debug()
    {
        auto                &c = console;
        std::array<u8, 8192> data;
        auto                 exit     = c.process->poll();
        bool                 received = false;
        for (bool err : {true, false})
        {
            auto count = err ? c.process->read_stderr(data, SteadyClock::now())
                             : c.process->read_stdout(data, SteadyClock::now());
            if (count && *count)
            {
                received   = true;
                auto &dest = err ? c.errors : c.buffer;
                dest.append(reinterpret_cast<const char *>(data.data()), *count);
                if (dest.size() > 65536)
                {
                    dest.erase(0, dest.size() - 65536);
                }
            }
        }
        for (size_t n; (n = c.buffer.find('\n')) != str::npos;)
        {
            auto message = c.buffer.substr(0, n);
            c.buffer.erase(0, n + 1);
            if (!message.starts_with("STUDIO_DEBUG "))
            {
                continue;
            }
            auto event = nlohmann::json::parse(message.substr(13), nullptr, false);
            if (!event.is_object() || !event.contains("line") || !event["line"].is_number_unsigned() ||
                !event["reason"].is_string() || !event["function"].is_string() || !event["values"].is_object())
            {
                continue;
            }
            auto line     = event["line"].get<size_t>();
            auto reason   = event["reason"].get<str>();
            c.paused      = event.value("paused", false);
            auto filename = event.value("file", c.source);
            auto summary  = std::format("{}    {}:{}    {}", reason, filename, line, event["function"].get<str>());
            str  report   = summary + "\n堆栈";
            for (auto &frame : event["stack"])
            {
                report += std::format("    {}  {}:{}", frame.at(2).get<str>(), frame.at(0).get<str>(),
                                      frame.at(1).get<size_t>());
            }
            if (!event["watches"].empty())
            {
                report += "\n监视";
                for (auto &[name, value] : event["watches"].items())
                {
                    report += "    " + name + " = " + value.get<str>();
                }
            }
            report += "\n变量";
            for (auto &[name, value] : event["values"].items())
            {
                report += "\n    " + name + " = " + value.get<str>();
            }
            take(c.output->set_text(report));
            pending.push_back(
                [this, summary, line, filename, reason]
                {
                    report_issue(reason == "暂停" ? "暂停" : "调试", filename, line, summary);
                });
        }
        if (!received && (!exit || *exit))
        {
            c.timer.cancel();
            c.paused = false;
            c.process.reset();
            if (!c.errors.empty() && is_valid_utf8(c.errors))
            {
                take(c.output->set_text(c.errors));
            }
            note(exit && (*exit)->succeeded() ? "动作执行完成" : "动作已退出，请查看调试输出");
        }
    }
} // namespace StudioProject
