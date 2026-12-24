#include "workbench.hpp"
#include "source.hpp"
#include <libsimple/platform/system_font.hpp>
#include <libsimple/reflection/data/sequence_view.hpp>
#include <iostream>

namespace StudioProject
{
    using namespace StudioUi;

    namespace fs = std::filesystem;

    Workbench::Workbench(Application &host, std::filesystem::path project, std::filesystem::path page_path, bool light,
                         bool verbose, const str &host_path, const str &candidate)
        : app(host), window(app.window()), root(std::move(project)), entry(std::move(page_path)),
          index(take(read(root, entry))), colors(fluent_palette(!light))
    {
        if (host_path.empty())
        {
            auto binary     = fs::path("simple-studio-preview");
            auto executable = take(current_module_path());
            binary.replace_extension(executable.extension());
            preview_host = executable.parent() / binary.string();
        }
        else
        {
            preview_host = Path {fs::absolute(host_path).native()};
        }
        take(window.set_theme(
            {.foreground = colors.text, .border = colors.border, .accent = colors.focus, .font_size = 15}));
        take(window.set_background(colors.canvas));
        if (auto font = resolve_system_font("monospace", U"0Wm"))
        {
            mono = take(app.load_font(
                {.path = font->path.to_string(), .family = "Studio Code", .face_index = font->face_index}));
        }
        auto page = std::make_unique<Container>(Flow::Grid);
        take(page->set_layout({
            .padding = {20, 16},
            .gap     = 12
        }));
        take(page->set_grid_columns({GridTrack::star()}));
        take(page->set_grid_rows(
            {GridTrack::pixels(40), GridTrack::star(), GridTrack::automatic(), GridTrack::pixels(38)}));
        auto *tools = add<Container>(*page, {}, Flow::Grid);
        take(tools->set_grid_rows({GridTrack::star()}));
        take(tools->set_grid_columns({GridTrack::star()}));
        bar = add<Container>(*tools, {.gap = 8}, Flow::Row);
        label(*bar, "项目工作台", colors.text, 21, 700, {.vertical_alignment = Alignment::Center});
        summary = label(*bar, "", colors.secondary_text, 14, 400, {.flex = 1, .vertical_alignment = Alignment::Center});
        summary->set_scroll_on_overflow(true);
        auto button = [&](Container &parent, str title, float width, bool primary, auto action)
        {
            auto *b       = add<Button>(parent, {.width = width, .height = 38, .padding = 4}, title);
            auto  caption = std::make_unique<TextBlock>(title);
            caption->set_wrap(false);
            take(caption->set_layout(
                {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
            take(b->set_content(std::move(caption)));
            take(b->set_pointer_focus(false));
            take(apply_fluent_button(*b, colors, primary));
            take(links.add(b->clicked.connect(action)));
            return b;
        };
        auto save_action = [this]
        {
            publish();
        };
        auto refresh_action = [this]
        {
            pending.push_back(
                [this]
                {
                    reload();
                });
        };
        auto go_back = [this]
        {
            pending.push_back(
                [this]
                {
                    previous();
                });
        };
        auto go_to = [this]
        {
            pending.push_back(
                [this]
                {
                    follow();
                });
        };
        auto close_active = [this]
        {
            if (active)
            {
                pending.push_back(
                    [this, id = *active]
                    {
                        remove(id);
                    });
            }
        };
        undo  = button(*bar, "撤销", 62, false,
                       [this]
                       {
                          take(tabs.at(*active).editor->undo());
                       });
        redo  = button(*bar, "重做", 62, false,
                       [this]
                       {
                          take(tabs.at(*active).editor->redo());
                       });
        save  = button(*bar, "保存", 68, true, save_action);
        close = button(*bar, "关闭", 62, false, close_active);
        button(*bar, "刷新", 68, false, refresh_action);
        back = button(*bar, "返回", 84, false, go_back);
        button(*bar, "转到定义", 94, false, go_to);
        confirm  = add<Container>(*tools, {.gap = 10, .row = 0, .column = 0}, Flow::Row);
        question = label(*confirm, "", colors.text, 16, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
        question->set_scroll_on_overflow(true);
        discard = button(*confirm, "放弃修改", 110, false,
                         [this]
                         {
                             pending.push_back(
                                 [this]
                                 {
                                     dismiss(true);
                                 });
                         });
        cancel  = button(*confirm, "取消", 90, true,
                         [this]
                         {
                            dismiss(false);
                         });
        take(confirm->set_visibility(Visibility::Collapsed));
        body = add<Container>(*page, {.gap = 14}, Flow::Grid);
        take(body->set_grid_columns({GridTrack::pixels(268), GridTrack::star()}));
        take(body->set_grid_rows({GridTrack::star()}));
        auto panel = [&]
        {
            auto *box = add<Container>(*body, {.padding = 14, .gap = 10}, Flow::Grid);
            take(box->set_grid_columns({GridTrack::star()}));
            take(box->set_style({.background = colors.surface}));
            take(box->set_corner_radius(10));
            return box;
        };
        auto *sidebar = panel();
        take(sidebar->set_grid_rows({GridTrack::star()}));
        navigation = add<Container>(*sidebar, {.gap = 10}, Flow::Grid);
        auto *left = navigation;
        take(left->set_grid_columns({GridTrack::star()}));
        take(left->set_grid_rows(
            {GridTrack::pixels(24), GridTrack::star(2), GridTrack::pixels(24), GridTrack::star(3)}));
        auto list = [&](Container &parent, str title)
        {
            auto *items = add<ListBox>(parent, {});
            items->set_semantics(title, Role::List);
            take(items->set_text_field(1));
            take(items->set_row_height(34));
            take(items->set_selection_border_visible(false));
            take(items->set_style({.background = colors.surface, .font_size = 14}));
            take(items->set_row_colors({.hover = colors.hover, .selection = colors.info_surface}));
            return items;
        };
        label(*left, "入口与依赖", colors.text, 16, 600);
        files = list(*left, "入口与依赖");
        label(*left, "导入与组件", colors.text, 16, 600);
        outline   = list(*left, "导入与组件");
        inspector = add<Container>(*sidebar, {.gap = 8}, Flow::Grid);
        take(inspector->set_visibility(Visibility::Collapsed));
        take(inspector->set_grid_columns({GridTrack::star()}));
        take(inspector->set_grid_rows({GridTrack::pixels(24), GridTrack::star(2), GridTrack::pixels(22),
                                       GridTrack::pixels(38), GridTrack::pixels(38), GridTrack::pixels(22),
                                       GridTrack::star()}));
        label(*inspector, "属性与绑定", colors.text, 16, 600);
        properties = list(*inspector, "属性与绑定");
        detail     = label(*inspector, "", colors.info_text, 14);
        detail->set_scroll_on_overflow(true);
        input = add<TextBox>(*inspector, {.height = 38, .padding = 7});
        take(input->set_style({.background = colors.canvas, .font_size = 14}));
        auto *actions = add<Container>(*inspector, {.gap = 8}, Flow::Row);
        auto  commit  = [this]
        {
            apply_field();
        };
        apply = button(*actions, "应用到草稿", 114, true, commit);
        write = button(*actions, "保存配置", 114, true, commit);
        button(*actions, "项目  F9", 110, false,
               [this]
               {
                   toggle_properties();
               });
        count      = label(*inspector, "", colors.text, 15, 600);
        references = list(*inspector, "项目引用");
        take(links.add(properties->changed.connect(
            [this](const str &)
            {
                if (auto row = properties->selected_index())
                {
                    select_field(*row, true);
                }
            })));
        take(links.add(properties->activated.connect(
            [this](const str &)
            {
                window.focus(input->id());
                take(input->select({0, input->buffer().text().size()}));
            })));
        take(links.add(references->changed.connect(
            [this](const str &)
            {
                pending.push_back(
                    [this]
                    {
                        follow_use();
                    });
            })));
        auto *right = panel();

        take(right->set_grid_rows({GridTrack::star(), GridTrack::pixels(24)}));
        dock = add<DockLayout>(*right, {});
        take(dock->set_style({.background = colors.canvas, .font_size = 14}));
        status = label(*right, "", colors.info_text, 14);
        status->set_scroll_on_overflow(true);
        auto *messages = add<Container>(*page, {.gap = 4}, Flow::Column);
        runtime        = label(*messages, "", colors.info_text, 14);
        runtime->set_scroll_on_overflow(true);
        take(runtime->set_visibility(Visibility::Collapsed));
        preview_status = label(*messages, "", colors.info_text, 14);
        preview_status->set_scroll_on_overflow(true);
        take(preview_status->set_visibility(Visibility::Collapsed));
        footer = add<Container>(*page, {.gap = 8}, Flow::Row);
        label(*footer, "Ctrl+S  保存    F12  定义    Alt+B  返回    F8  待核对    F5  重读    F6  焦点",
              colors.secondary_text, 14, 400, {.flex = 1, .vertical_alignment = Alignment::Center});
        auto run = [this]
        {
            start_preview();
        };
        auto stop = [this]
        {
            stop_preview("预览已停止");
        };
        auto toggle = [this]
        {
            toggle_properties();
        };
        auto alternate = [this]
        {
            start_preview(true);
        };
        button(*footer, "属性  F9", 96, false, toggle);
        button(*footer, "预览 A  F7", 105, true, run);
        button(*footer, "预览 B  F10", 116, false, alternate);
        stop_preview_button = button(*footer, "停止", 68, false, stop);
        take(stop_preview_button->set_enabled(false));
        if (!candidate.empty())
        {
            run_session     = std::make_unique<Run>();
            auto &session   = *run_session;
            session.profile = fs::absolute(candidate);
            session.scope   = take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 1}));
            auto *line      = add<Container>(*messages, {.height = 38, .gap = 8}, Flow::Row);
            session.status =
                label(*line, "", colors.text, 14, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
            session.status->set_scroll_on_overflow(true);
            session.build    = button(*line, "调试  F11", 106, true,
                                      [this]
                                      {
                                       start_run(false);
                                      });
            session.test     = button(*line, "回归  F2", 102, false,
                                      [this]
                                      {
                                      start_run(true);
                                      });
            session.stop     = button(*line, "结束", 68, false,
                                      [this]
                                      {
                                      stop_run();
                                      });
            session.versions = label(*messages, "", colors.secondary_text, 14);
            session.versions->set_scroll_on_overflow(true);
            take(session.versions->set_visibility(Visibility::Collapsed));
            run_note("构建并启动    " + Path {session.profile.native()}.filename());
            session.timer = take(app.runtime().scheduler()->schedule_every(
                std::chrono::milliseconds(150), PeriodicPolicy::FixedRateSkip, app.runtime().main_executor(),
                [this]
                {
                    poll_run();
                }));
        }
        window.set_root(std::move(page));
        workspace = take(DockWorkspace::create(app, window, *dock));
        take(links.add(files->changed.connect(
            [this](const str &)
            {
                pending.push_back(
                    [this, id = size_t(*files->selected_index())]
                    {
                        open(id);
                    });
            })));
        take(links.add(files->activated.connect(
            [this](const str &)
            {
                pending.push_back(
                    [this, id = size_t(*files->selected_index())]
                    {
                        open(id, {}, true);
                    });
            })));
        take(links.add(outline->changed.connect(
            [this](const str &)
            {
                const auto id = *active;
                open(id, index.files[id].symbols[*outline->selected_index()].range);
            })));
        take(links.add(outline->activated.connect(
            [go_to](const str &)
            {
                go_to();
            })));
        take(links.add(dock->selected.connect(
            [this](const str &key)
            {
                pending.push_back(
                    [this, id = size_t(std::stoul(key))]
                    {
                        open(id, {}, true);
                    });
            })));
        take(links.add(window.close_requested.connect(
            [this](WindowCloseRequest &request)
            {
                if (allow_exit)
                {
                    return;
                }
                if (std::ranges::any_of(index.files,
                                        [](const File &file)
                                        {
                                            return file.session.document()->dirty();
                                        }))
                {
                    request.reject("项目有未保存的修改");
                    ask({});
                }
            })));
        take(links.add(app.updating.connect(
            [this]
            {
                update();
            })));
        auto shortcut = [&](str key, auto action)
        {
            take(links.add(window.register_shortcut(
                take(KeyGesture::parse(key)),
                [this, action]
                {
                    if (!closing && !exiting)
                    {
                        action();
                    }
                },
                ShortcutPhase::BeforeControls)));
        };
        shortcut("Ctrl+S", save_action);
        shortcut("Ctrl+W", close_active);
        shortcut("F5", refresh_action);
        shortcut("F7", run);
        if (run_session)
        {
            shortcut("F11",
                     [this]
                     {
                         start_run(false);
                     });
            shortcut("F2",
                     [this]
                     {
                         start_run(true);
                     });
            shortcut("Shift+F11",
                     [this]
                     {
                         stop_run();
                     });
        }
        shortcut("F9", toggle);
        shortcut("F10", alternate);
        shortcut("Shift+F7", stop);
        shortcut("F12", go_to);
        shortcut("Alt+B", go_back);
        shortcut("F8",
                 [this]
                 {
                     pending.push_back(
                         [this]
                         {
                             next_problem();
                         });
                 });
        shortcut("Ctrl+Q",
                 [this]
                 {
                     app.request_close();
                 });
        shortcut("F6",
                 [this]
                 {
                     if (inspecting)
                     {
                         window.focus(properties->focused()             ? input->id()
                                      : input->focused()                ? references->id()
                                      : references->focused() && active ? tabs.at(*active).editor->id()
                                                                        : properties->id());
                         return;
                     }
                     window.focus(files->focused()               ? outline->id()
                                  : outline->focused() && active ? tabs.at(*active).editor->id()
                                                                 : files->id());
                 });
        if (verbose)
        {
            take(links.add(window.presented.connect(
                [this](const FrameStatistics &frame)
                {
                    if (!report)
                    {
                        return;
                    }
                    report = false;
                    std::cout << "frame=" << frame.submitted;
                    if (active)
                    {
                        const auto &file      = index.files[*active];
                        auto       &doc       = *file.session.document();
                        const auto  selection = tabs.at(*active).editor->buffer().selection();
                        std::cout << " file=" << file.name << " range=" << take(doc.raw_offset(selection.anchor)) << "-"
                                  << take(doc.raw_offset(selection.caret)) << " history=" << history.size()
                                  << " dirty=" << doc.dirty() << " tabs=" << tabs.size()
                                  << " scroll=" << tabs.at(*active).editor->text_scroll().y;
                    }
                    if (inspecting)
                    {
                        std::cout << " panel=" << detail->text() << " " << count->text();
                    }
                    if (run_session)
                    {
                        std::cout << " run=" << run_session->status->text() << " " << run_session->versions->text();
                    }
                    if (preview)
                    {
                        std::cout << " preview_pid=" << preview->child.id();
                    }
                    std::cout << " " << summary->text() << " " << status->text() << " " << question->text() << " "
                              << runtime->text() << " " << preview_status->text() << std::endl;
                })));
        }
        refresh_files();
        open(0);
        window.focus(files->id());
    }

    void Workbench::note(str message)
    {
        take(status->set_text(std::move(message)));
        report = true;
        window.request_redraw();
    }

    void Workbench::populate(ListBox &box, std::vector<str> rows)
    {
        auto source = take(make_reflected_sequence_view(Any {std::move(rows)}, {71, ++revision},
                                                        {.stable_key = [](const Any &, u64 row) -> Result<str>
                                                         {
                                                             return std::to_string(row);
                                                         }}));
        take(box.set_source(std::move(source)));
        take(box.set_selected_key({}));
        take(box.scroll_to(0));
    }

    void Workbench::refresh_files()
    {
        std::vector<str> names;
        for (const auto &file : index.files)
        {
            bool warning =
                file.session.document()->error().has_value() || std::ranges::any_of(file.symbols,
                                                                                    [](const Symbol &s)
                                                                                    {
                                                                                        return !s.problem.empty();
                                                                                    });
            names.push_back((warning ? "!  " : "") + file.name);
        }
        populate(*files, std::move(names));
        take(summary->set_text(std::format("{} 个文件    {} 个组件    {} 处待核对", index.files.size(),
                                           index.components, index.problems.size())));
        if (active)
        {
            take(files->set_selected_key(std::to_string(*active)));
        }
    }

    void Workbench::outline_for(size_t id)
    {
        auto                             &file = index.files[id];
        auto                             &doc  = *file.session.document();
        auto                             &tab  = tabs.at(id);
        std::vector<str>                  rows;
        std::vector<TextPresentationSpan> styles;
        size_t                            line = 1, offset = 0;
        for (const auto &s : file.symbols)
        {
            auto begin = take(doc.view_offset(s.range.begin));
            line += std::count(doc.view().begin() + offset, doc.view().begin() + begin, '\n');
            offset = begin;
            rows.push_back(std::format("{}{}    {}", s.problem.empty() ? "" : "!  ", line, s.title));
            styles.push_back({
                begin, take(doc.view_offset(s.range.end)),
                s.problem.empty() ? colors.info_text : Color {.92f, .39f, .22f, 1}
            });
        }
        populate(*outline, std::move(rows));
        take(tab.editor->set_text_presentation(tab.editor->text_revision(), std::move(styles)));
        take(tab.item->set_header((doc.dirty() ? "*  " : "") + file.name));
    }

    void Workbench::update_buttons()
    {
        auto *doc = active ? index.files[*active].session.document().get() : nullptr;
        take(undo->set_enabled(doc && doc->can_undo()));
        take(redo->set_enabled(doc && doc->can_redo()));
        take(save->set_enabled(doc && doc->dirty()));
        take(close->set_enabled(active.has_value()));
        take(back->set_enabled(!history.empty()));
    }

    void Workbench::open(size_t id, std::optional<UiSourceRange> range, bool focus)
    {
        auto      &file = index.files[id];
        auto      &doc  = *file.session.document();
        const auto key  = std::to_string(id);
        if (!tabs.contains(id))
        {
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key(key));
            take(pane->set_header(file.name));
            take(pane->set_can_float(false));
            take(pane->set_can_auto_hide(false));
            auto *editor = add<TextArea>(*pane, {
                                                    .padding = {10, 8},
                                                    .flex    = 1
            });
            editor->set_wrap(false);
            editor->set_retain_selection_on_blur(true);
            take(editor->set_accepts_return(true));
            take(editor->set_accepts_tab(true));
            take(editor->set_line_numbers(true));
            take(editor->set_document_source(file.session.document()));
            take(editor->set_style({.background = colors.canvas, .font_size = 15}));
            if (mono)
            {
                take(editor->set_text_font(mono));
            }
            Tab tab {editor, pane.get()};
            tab.edited  = take(editor->changed.connect(
                [this, id](const str &)
                {
                    active = id;
                    edited = true;
                    window.invalidate_close_approval();
                }));
            tab.closing = take(pane->close_requested.connect(
                [this, id](DockCloseRequest &request)
                {
                    if (request.reason() == DockCloseReason::Hide)
                    {
                        request.reject("通过文档会话关闭");
                        pending.push_back(
                            [this, id]
                            {
                                remove(id);
                            });
                    }
                }));
            if (auto registered = workspace->register_item(std::move(pane)); !registered)
            {
                note(registered.error().message);
                return;
            }
            tabs.emplace(id, std::move(tab));
        }
        auto &tab = tabs.at(id);
        if (active != id)
        {
            if (auto result = dock->select(key); !result)
            {
                note(result.error().message);
                return;
            }
            active = id;
            take(files->set_selected_key(key));
            take(files->scroll_to(id > 2 ? id - 2 : 0));
            outline_for(id);
        }
        if (focus)
        {
            window.focus(tab.editor->id());
        }
        str hint = file.name + (doc.dirty() ? "    未保存" : "");
        if (range)
        {
            auto found = std::ranges::find(file.symbols, *range, &Symbol::range);
            if (found != file.symbols.end())
            {
                size_t row = found - file.symbols.begin();
                if (outline->selected_key() != std::to_string(row))
                {
                    take(outline->set_selected_key(std::to_string(row)));
                    take(outline->scroll_to(row > 2 ? row - 2 : 0));
                }
                hint = found->title;
                if (!found->problem.empty())
                {
                    hint += "    " + found->problem;
                }
                else if (found->target)
                {
                    const auto &target = index.files[found->target->file];
                    const auto &text   = target.session.document()->text();
                    hint += std::format("    →    {}  第 {} 行", target.name,
                                        1 + std::count(text.begin(), text.begin() + found->target->range.begin, '\n'));
                }
            }
            take(tab.editor->select({take(doc.view_offset(range->begin)), take(doc.view_offset(range->end))}));
        }
        note(hint);
        update_buttons();
    }

    void Workbench::update()
    {
        if (edited)
        {
            edited = false;
            if (preview && !preview->stale)
            {
                preview->stale = true;
                preview_note("源码有变化，按 F7 更新预览");
            }
            index.rebuild();
            inspected.reset();
            refresh_files();
            outline_for(*active);
            update_buttons();
            const auto &file    = index.files[*active];
            const auto &doc     = *file.session.document();
            str         message = file.name + (doc.dirty() ? "    未保存" : "    与保存版本一致");
            if (doc.error())
            {
                auto at = ui_error_location(*doc.error());
                if (at)
                {
                    message += std::format("    {}:{}", at->line, at->column);
                }
                message += "    " + doc.error()->message;
            }
            else if (index.imports_changed)
            {
                message += "    导入已更改，保存后按 F5 重新读取";
            }
            note(message);
        }
        for (auto &action : std::exchange(pending, {}))
        {
            action();
        }
        if (!closing && !exiting)
        {
            for (auto &[id, tab] : tabs)
            {
                if (tab.editor->focused() && id != active)
                {
                    open(id);
                    break;
                }
            }
            if (inspecting)
            {
                sync_properties();
            }
        }
    }

    void Workbench::follow()
    {
        if (!active)
        {
            return;
        }
        auto       &file  = index.files[*active];
        const auto &doc   = *file.session.document();
        const auto  caret = take(doc.raw_offset(tabs.at(*active).editor->buffer().selection().caret));
        auto        found = std::ranges::find_if(file.symbols,
                                                 [caret](const Symbol &s)
                                                 {
                                              return s.range.begin <= caret && caret <= s.range.end;
                                                 });
        if (found == file.symbols.end() || !found->target)
        {
            note(found != file.symbols.end() && !found->problem.empty() ? found->problem : "请选择导入路径或组件引用");
            return;
        }
        const auto *editor = tabs.at(*active).editor;
        history.push_back({
            {*active, found->range},
            doc.revision(),
            editor->buffer().selection(),
            editor->text_scroll()
        });
        if (found->target->range == UiSourceRange {})
        {
            open(found->target->file, {}, true);
        }
        else
        {
            open(found->target->file, found->target->range, true);
        }
    }

    void Workbench::previous()
    {
        if (history.empty())
        {
            return;
        }
        const auto [position, version, selection, scroll] = history.back();
        history.pop_back();
        if (index.files[position.file].session.document()->revision() != version)
        {
            open(position.file, {}, true);
            note("来源已编辑，保留当前选区");
            return;
        }
        open(position.file, position.range, true);
        auto *editor = tabs.at(position.file).editor;
        take(editor->select(selection));
        editor->set_text_scroll(scroll);
    }

    void Workbench::next_problem()
    {
        if (index.problems.empty())
        {
            note("当前项目没有待核对项");
            return;
        }
        auto next = index.problems.begin();
        if (active)
        {
            const auto caret = take(index.files[*active].session.document()->raw_offset(
                tabs.at(*active).editor->buffer().selection().caret));
            next             = std::ranges::find_if(index.problems,
                                                    [&](const Position &p)
                                                    {
                                            return p.file > *active || (p.file == *active && p.range.begin > caret);
                                                    });
            if (next == index.problems.end())
            {
                next = index.problems.begin();
            }
        }
        open(next->file, next->range, true);
    }

    void Workbench::publish()
    {
        if (!active)
        {
            return;
        }
        auto &file = index.files[*active];
        if (!file.session.document()->dirty())
        {
            return;
        }
        if (tabs.at(*active).editor->buffer().preedit())
        {
            note("请先完成输入法组合");
            return;
        }
        if (file.session.document()->error())
        {
            note(file.name + "    请先修复语法错误，再保存。草稿仍在。");
            return;
        }
        if (!StudioSource::resolve(root, *file.session.path()))
        {
            note(file.name + "    文件路径已变化，未保存");
            return;
        }
        const auto saved = file.session.save_current();
        if (saved.published())
        {
            take(tabs.at(*active).item->set_header(file.name));
            update_buttons();
            note(file.name + (saved.succeeded() ? "    已保存" : "    已写入，但未确认持久化"));
        }
        else
        {
            note(file.name + "    " +
                 (saved.error && saved.error->kind == ErrorKind::ExternalModification
                      ? "检测到外部修改，未覆盖。草稿仍在。"
                      : "未保存，草稿仍在。" + (saved.error ? saved.error->message : "")));
        }
    }

    void Workbench::ask(std::optional<size_t> tab)
    {
        closing    = tab;
        exiting    = !tab;
        auto count = std::ranges::count_if(index.files,
                                           [](const File &f)
                                           {
                                               return f.session.document()->dirty();
                                           });
        take(question->set_text(tab ? index.files[*tab].name + " 有未保存的修改，放弃并关闭？"
                                    : std::format("有 {} 份未保存的文档，放弃全部修改并退出？", count)));
        take(bar->set_visibility(Visibility::Collapsed));
        take(body->set_enabled(false));
        take(footer->set_enabled(false));
        take(confirm->set_visibility(Visibility::Visible));
        window.focus(cancel->id());
        report = true;
    }

    void Workbench::dismiss(bool discard_changes)
    {
        auto id   = std::exchange(closing, {});
        bool quit = std::exchange(exiting, false);
        take(confirm->set_visibility(Visibility::Collapsed));
        take(question->set_text(""));
        take(bar->set_visibility(Visibility::Visible));
        take(body->set_enabled(true));
        take(footer->set_enabled(true));
        if (discard_changes && quit)
        {
            allow_exit = true;
            app.request_close();
            return;
        }
        if (discard_changes && id)
        {
            remove(*id, true);
        }
        else
        {
            if (active)
            {
                window.focus(tabs.at(*active).editor->id());
            }
            note("已取消关闭，保留所有草稿");
        }
    }

    void Workbench::remove(size_t id, bool discard_changes)
    {
        if (!tabs.contains(id))
        {
            return;
        }
        auto &file = index.files[id];
        if (!discard_changes && file.session.document()->dirty())
        {
            ask(id);
            return;
        }
        if (auto result = workspace->remove_item(std::to_string(id)); !result)
        {
            note(result.error().message);
            return;
        }
        tabs.erase(id);
        inspected.reset();
        std::erase_if(history,
                      [id](const auto &step)
                      {
                          return step.source.file == id;
                      });
        file.session.document()->discard_changes();
        if (discard_changes)
        {
            if (preview)
            {
                stop_preview("已放弃草稿，按 F7 重新预览");
            }
            index.rebuild();
            refresh_files();
            if (active && active != id)
            {
                outline_for(*active);
            }
        }
        if (active == id)
        {
            active.reset();
        }
        if (!active)
        {
            for (auto &[key, tab] : tabs)
            {
                if (tab.item->visible())
                {
                    open(key, {}, true);
                    break;
                }
            }
        }
        if (!active)
        {
            if (inspecting)
            {
                toggle_properties();
            }
            take(files->set_selected_key({}));
            populate(*outline, {});
            note("从左侧打开文件");
        }
        update_buttons();
    }

    str Workbench::locate(const InspectionTree &live, const InspectionTree &original, const InspectionNode &node)
    {
        const auto &d       = node.declaration;
        const auto  record  = std::format("运行时  #{}    {}    {}:{}:{}", node.id, d.component,
                                          Path {node.source.file}.filename(), node.source.line, node.source.column);
        auto        message = [&](str text)
        {
            take(runtime->set_visibility(Visibility::Visible));
            take(runtime->set_text(record + "    " + text));
            report = true;
            return text;
        };
        if (auto ok = StudioSource::verify(live, original.window, original.scene, node); !ok)
        {
            return message(ok.error().message);
        }
        if (closing || exiting)
        {
            return message("请先处理工作台的关闭确认");
        }
        str                              name, detail;
        std::vector<std::pair<str, str>> versions;
        UiSourceRange                    range;
        if (!d.dependency_digest.empty())
        {
            auto location = StudioSource::locate_import(root, live, node);
            if (!location)
            {
                return message(location.error().message);
            }
            if (location->entry != index.files.front().name)
            {
                return message("目标入口与工作台不符");
            }
            name     = location->file;
            versions = std::move(location->versions);
            range    = location->type;
            detail   = location->instance + "    " + location->definition;
        }
        else
        {
            auto path = StudioSource::resolve(root, Path {node.source.file});
            if (!path)
            {
                return message(path.error().message);
            }
            auto disk = UiDocument::load(Path {path->native()});
            if (!disk || disk->source_snapshot()->digest != d.digest)
            {
                return message("磁盘源码与运行时版本不同");
            }
            const auto source = disk->source_snapshot();
            const auto it     = std::ranges::find(source->nodes, UiSourceRange {size_t(d.begin), size_t(d.end)},
                                                  &UiSourceNode::declaration);
            if (it == source->nodes.end() || it->component != d.component || it->name != node.name ||
                (node.type != it->type && node.type != "Simple.NativeGui." + it->type))
            {
                return message("声明与实例不匹配");
            }
            range = it->type_range;
            name  = Path {node.source.file}.get_relative_path(Path {root.native()});
            versions.emplace_back(name, d.digest);
        }
        const auto found = std::ranges::find(index.files, name, &File::name);
        if (found == index.files.end())
        {
            return message("声明不在当前项目入口内");
        }
        for (const auto &[path, digest] : versions)
        {
            auto match = std::ranges::find(index.files, path, &File::name);
            if (match == index.files.end())
            {
                return message("工作台依赖已变化，请重新读取项目");
            }
            const auto snapshot = match->session.document()->snapshot();
            if (!snapshot || snapshot->digest != digest)
            {
                return message(path + " 工作台与运行时版本不同，保留当前草稿");
            }
        }
        auto id = size_t(found - index.files.begin());
        open(id, range, true);
        return message("已定位  " + name + "    " + detail);
    }

    void Workbench::reload()
    {
        for (auto &[id, tab] : tabs)
        {
            if (index.files[id].session.document()->dirty() || tab.editor->buffer().preedit())
            {
                note(index.files[id].name + "    请先保存或关闭草稿，再刷新项目");
                return;
            }
        }
        auto next = read(root, entry);
        if (!next)
        {
            note("刷新失败，保留上次快照    " + next.error().message);
            return;
        }
        while (!tabs.empty())
        {
            auto id = tabs.begin()->first;
            remove(id);
            if (tabs.contains(id))
            {
                return;
            }
        }
        if (preview)
        {
            stop_preview("项目已重读，按 F7 重新预览");
        }
        if (run_session)
        {
            stop_run();
        }
        index = std::move(*next);
        history.clear();
        refresh_files();
        open(0);
    }
} // namespace StudioProject
