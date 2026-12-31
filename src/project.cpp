#include "workbench.hpp"
#include "candidate_review.hpp"
#include "layout_inspector.hpp"
#include "artboards.hpp"
#include "design_library.hpp"
#include "assistant_configuration.hpp"
#ifdef STUDIO_NATIVE_ASSISTANT
#include "native_assistant.hpp"
#elif defined(STUDIO_ASSISTANT_BROWSER)
#include "assistant_panel.hpp"
#endif
#include "source.hpp"
#include "profile.hpp"
#include "script_language.hpp"
#include <libsimple/extras/crypto/crypto.hpp>
#include <libsimple/native_gui/menu.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/native_gui/image.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/reflection/data/sequence_view.hpp>
#include <cctype>
#include <iostream>
#include <fstream>
#include <libsimple/core/i18n/source.hpp>
#include <nlohmann/json.hpp>

namespace StudioProject
{
    using namespace StudioUi;

    namespace fs = std::filesystem;

    static Index open_project(const fs::path &root, const fs::path &entry, bool verbose)
    {
        const auto start = std::chrono::steady_clock::now();
        auto       index = take(read(root, entry));
        if (verbose)
        {
            const auto time = std::chrono::steady_clock::now() - start;
            std::cout << "index_files=" << index.files.size()
                      << " index_us=" << std::chrono::duration_cast<std::chrono::microseconds>(time).count()
                      << std::endl;
        }
        return index;
    }

    Workbench::Workbench(Application &host, std::filesystem::path project, std::filesystem::path page_path, bool light,
                         bool verbose, const Workspace &session, AssistantRuntime *assistant_runtime)
        : app(host), window(app.window()), root(std::move(project)), entry(std::move(page_path)),
          index(entry.empty() ? Index {} : open_project(root, entry, verbose)), colors(fluent_palette(!light)),
          settings(session)
    {
        const auto &host_path = settings.host;
        const auto &candidate = settings.candidate;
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
            {.foreground = colors.text, .border = colors.border, .accent = colors.accent, .font_size = 15}));
        take(window.set_background(colors.canvas));
        if (auto font = resolve_system_font("monospace", U"0Wm"))
        {
            mono = take(app.load_font(
                {.path = font->path.to_string(), .family = "Studio Code", .face_index = font->face_index}));
        }
        if (auto font = resolve_system_font("sans-serif", U"项目源码"))
        {
            take(app.load_font({.path       = font->path.to_string(),
                                .family     = "Studio CJK",
                                .fallback   = true,
                                .face_index = font->face_index}));
        }
        if (auto font = resolve_system_font("sans-serif", U"▸▾"))
        {
            take(app.load_font({.path       = font->path.to_string(),
                                .family     = "Studio Symbols",
                                .fallback   = true,
                                .face_index = font->face_index}));
        }
        take(load_studio_icons(app, true));
        dark               = !light;
        auto      document = take(UiDocument::load(Path::app_binary_dir() / "ui/Workbench.gui"));
        UiContext context;
        context.resources = std::make_shared<UiResources>();
        take(context.resources->set_snapshot({
            {"dark", dark}
        }));
        auto page          = take(document.instantiate(window, "Main", context));
        auto project_pane  = take(document.instantiate(window, "ProjectPane", context));
        auto outline_pane  = take(document.instantiate(window, "OutlinePane", context));
        auto property_pane = take(document.instantiate(window, "PropertyPane", context));
        auto attach_panel  = [&](ToolPanel &panel, const str &name)
        {
            panel.slot    = dynamic_cast<Container *>(page->named(name + "Slot"));
            auto content  = take(document.instantiate(window, name, context));
            panel.content = content.get();
            panel.slot->append(std::move(content));
        };
        attach_panel(design_tools, "DesignTools");
        attach_panel(test_results, "TestResults");
        auto named = [&]<typename T>(T *&target, const char *name)
        {
            for (auto *component : {page.get(), project_pane.get(), outline_pane.get(), property_pane.get(),
                                    design_tools.content, test_results.content})
            {
                if ((target = dynamic_cast<T *>(component->named(name))))
                {
                    return;
                }
            }
            throw std::runtime_error(std::format("Workbench.gui 缺少控件或类型错误    {}", name));
        };
        MenuButton *file_menu, *view_menu, *run_menu;
        named(file_menu, "FileMenu");
        named(view_menu, "ViewMenu");
        named(run_menu, "RunMenu");
        for (auto *menu : {file_menu, view_menu, run_menu})
        {
            take(menu->set_menu_background(colors.surface));
            take(menu->set_menu_foreground(colors.text));
            take(menu->header().set_style({
                .foreground   = colors.text,
                .background   = Color {0, 0, 0, 0},
                .border_width = 0
            }));
        }
        auto command = [&](const char *name, auto action, MenuButton *menu = nullptr, str label = {}, str key = {},
                           ShortcutPhase phase = ShortcutPhase::AfterControls)
        {
            Button *button;
            named(button, name);
            take(button->set_pointer_focus(false));
            auto guarded = [this, action]
            {
                if (!candidate_saving())
                {
                    action();
                }
            };
            take(links.add(button->clicked.connect(guarded)));
            if (menu)
            {
                auto item = std::make_unique<MenuItem>();
                actions.push_back({
                    {name, label, key},
                    button,
                    guarded
                });
                take(item->set_text(std::move(label)));
                if (phase == ShortcutPhase::BeforeControls)
                {
                    // The embedded runtime consumes forwarded keys, including function keys.
                    take(links.add(button->register_shortcut(take(KeyGesture::parse(key)), guarded, phase)));
                    take(item->set_shortcut_hint(key));
                }
                else
                {
                    take(item->set_shortcut(key));
                }
                take(links.add(item->clicked.connect(guarded)));
                menu_buttons.emplace_back(item.get(), button);
                take(menu->append_item(std::move(item)));
            }
            return button;
        };
#ifdef _WIN32
        ImageView *brand;
        named(brand, "Brand");
        take(links.add(brand->loaded.connect(
            [this, brand]
            {
                const auto     &frame = *brand->frame();
                Platform::Image icon;
                icon.width  = frame.width;
                icon.height = frame.height;
                icon.stride = frame.stride;
                icon.pixels.assign(frame.pixels.begin(), frame.pixels.end());
                if (auto result = window.native_window()->set_icon(std::span {&icon, 1}); !result)
                {
                    note(result.error().message);
                }
            })));
#endif
        named(bar, "Commands");
        named(body, "Body");
        named(confirm, "Confirm");
        named(question, "Question");
        named(dock, "Documents");
        named(suggestions, "Suggestions");
        named(palette, "Palette");
        named(palette_title, "PaletteTitle");
        auto compile = std::make_unique<MenuItem>();
        take(compile->set_text("编译翻译"));
        take(compile->set_shortcut("Ctrl+F10"));
        take(links.add(compile->clicked.connect(
            [this]
            {
                compile_translations();
            })));

        if (verbose)
        {
            take(links.add(palette->query_changed.connect(
                [this](const str &)
                {
                    report_palette = true;
                })));
        }
        take(links.add(palette->executed.connect(
            [this](const str &)
            {
                suggestions->close();
                if (active)
                {
                    window.focus(tabs.at(*active).editor->id());
                }
            })));
        auto completion = std::make_unique<MenuItem>();
        take(completion->set_text("源码补全"));
        take(completion->set_shortcut("Ctrl+J"));
        take(links.add(completion->clicked.connect(
            [this]
            {
                suggest();
            })));
        take(file_menu->append_item(std::move(completion)));
        named(detail, "Detail");
        named(field_help, "FieldHelp");
        named(input, "Input");
        named(count, "Count");
        named(status, "Status");
        named(recovery_notice, "RecoveryNotice");
        named(summary, "Summary");
        named(runtime, "Runtime");
        named(preview_status, "PreviewStatus");
        take(links.add(dynamic_cast<Button *>(page->named("PreviewDiagnosticsButton"))
                           ->clicked.connect(
                               [this]
                               {
                                   show_preview_diagnostics();
                               })));
        named(popup_anchor, "PopupAnchor");
        named(caption, "DocumentTitle");
        named(position, "Position");
        named(document_type, "DocumentType");
        named(document_mode, "DocumentMode");
        named(caret_info, "CaretInfo");
        auto list = [&](auto *&target, const char *name)
        {
            named(target, name);
            take(target->set_selection_border_visible(false));
            take(target->set_row_colors({.hover = colors.hover, .selection = colors.info_surface}));
        };
        named(design_surface, "DesignSurface");
        named(design_storage, "DesignStorage");
        design_parent = design_storage;
        canvas_view   = command("CanvasView",
                                [this]
                                {
                                  pending.push_back(
                                      [this]
                                      {
                                          select_view(true, true, true);
                                      });
                                });
        split_view    = command("SplitView",
                                [this]
                                {
                                 pending.push_back(
                                     [this]
                                     {
                                         select_view(true, false, true);
                                     });
                                });
        code_view     = command("CodeView",
                                [this]
                                {
                                pending.push_back(
                                    [this]
                                    {
                                        select_view(false, false, true);
                                    });
                                });
        gap_less      = command("GapLess",
                                [this]
                                {
                               pending.push_back(
                                   [this]
                                   {
                                       adjust_gap(-1);
                                   });
                                });
        gap_more      = command("GapMore",
                                [this]
                                {
                               pending.push_back(
                                   [this]
                                   {
                                       adjust_gap(1);
                                   });
                                });
        take(code_view->set_style({.foreground = colors.info_text, .background = colors.info_surface}));
        named(source_header, "SourceHeader");
        named(source_footer, "SourceFooter");
        named(selection_header, "SelectionHeader");
        named(selection_footer, "SelectionFooter");
        named(theme_value_row, "ThemeValue");
        named(search_attribute, "AttributeSearch");
        named(attribute_input, "AttributeInput");
        named(attribute_color, "AttributeColor");
        named(resource_thumbnail, "ResourceThumbnail");
        named(attribute_label, "AttributeLabel");
        named(attribute_status, "AttributeStatus");
        named(selection_label, "SelectionLabel");
        named(category, "AttributeCategory");
        LookupSpec categories;
        for (str group : {"常用", "全部", "本地", "布局", "样式", "附加", "常规", "表达式", "收藏"})
        {
            categories.entries.push_back({group, group, group});
        }
        take(category->set_options(std::move(categories)));
        take(category->set_selection({
            {"常用", str("常用")}
        }));
        take(links.add(search_attribute->changed.connect(
            [this](const auto &)
            {
                filter_attributes();
            })));
        take(links.add(category->selection_changed.connect(
            [this](const auto &)
            {
                filter_attributes();
            })));
        named(design_status, "DesignStatus");
        named(toolbox, "Toolbox");
        named(viewport, "Artboard");
        named(extract_name, "ExtractName");
        named(changes, "Changes");
        named(mount_message, "MountMessage");
        named(component_value, "ComponentValue");
        named(component_bar, "ComponentBar");
        named(component_field, "ComponentField");
        named(edit_scope, "EditScope");
        Container *grid;
        Button    *drag;
        named(grid, "CanvasGrid");
        named(drag, "DragTool");
        auto design_action = [&](const char *name, auto action)
        {
            return command(name,
                           [this, action]
                           {
                               pending.push_back(
                                   [this, action]
                                   {
                                       if (designing)
                                       {
                                           action();
                                       }
                                   });
                           });
        };
        auto *bind_command  = design_action("BindAttribute",
                                            [this]
                                            {
                                               design_options(Options::Bind);
                                            });
        auto *event_command = design_action("EventAttribute",
                                            [this]
                                            {
                                                design_options(Options::Event);
                                            });
        auto *theme_command = design_action("ThemeAttribute",
                                            [this]
                                            {
                                                design_options(Options::Theme);
                                            });
        reset_attribute     = design_action("ResetAttribute",
                                            [this]
                                            {
                                            write_attribute(true);
                                            });
        apply_attribute     = design_action("ApplyAttribute",
                                            [this]
                                            {
                                            write_attribute(false);
                                            });
        trace_attribute     = design_action("TraceAttribute",
                                            [this]
                                            {
                                            follow_origin();
                                            });
        named(favorite, "FavoriteLabel");
        named(zoom_label, "ScaleLabel");
        named(extract_label, "ExtractLabel");
        design_action("Favorite",
                      [this]
                      {
                          if (toolbox->selection().empty())
                          {
                              return;
                          }
                          auto key = toolbox->selection().front().key;
                          if (!favorites.erase(key))
                          {
                              favorites.insert(key);
                          }
                          catalog();
                          schedule_checkpoint();
                      });
        design_action("ActualSize",
                      [this]
                      {
                          zoom(1);
                      });
        design_action("FitCanvas",
                      [this]
                      {
                          zoom(0);
                      });
        design_action("ZoomIn",
                      [this]
                      {
                          zoom(viewport->zoom() * 1.25f);
                      });
        design_action("ZoomOut",
                      [this]
                      {
                          zoom(viewport->zoom() * .8f);
                      });

        Container *tree_host;
        named(tree_host, "StructureHost");
        setup_design(*grid, *drag, page.get(), *tree_host);
        named(files, "Files");
        take(files->set_row_colors({.hover = colors.hover, .selection = colors.info_surface}));
        list(outline, "Outline");
        named(properties, "Properties");
        named(field_selector, "FieldSelector");
        named(binding_editor, "BindingEditor");
        static const auto grid_locale = []
        {
            using Json            = nlohmann::json;
            const str      domain = "libsimple.native_gui";
            const I18n::Tr tr(domain, "property-grid");
            Json           base = {
                {"domain",       domain        },
                {"sourceLocale", "en"          },
                {"messages",     Json::object()}
            };
            Json catalog = {
                {"domain",   domain          },
                {"version",  1               },
                {"locale",   "zh-CN"         },
                {"rule",     "zh-cardinal-v1"},
                {"messages", Json::array()   }
            };
            for (const auto &[key, text] : {
                     std::pair {"Search",                   "筛选"    },
                     {"Search loaded properties", "筛选属性"},
                     {"Invalid value",            "格式错误"},
                     {"Refresh",                  "刷新"    },
                     {"Property rows",            "属性行"  },
                     {"Apply",                    "应用"    },
                     {"Cancel",                   "取消"    },
                     {"Null",                     "空值"    },
                     {"Left",                     "左"      },
                     {"Top",                      "上"      },
                     {"Right",                    "右"      },
                     {"Bottom",                   "下"      }
            })
            {
                auto msg                 = std::get<Message>(tr(key).value());
                base["messages"][msg.id] = {
                    {"parameters", Json::object()},
                    {"text",       key           }
                };
                catalog["messages"].push_back({
                    {"id",        msg.id       },
                    {"signature", msg.signature},
                    {"forms",     {text}       }
                });
            }
            auto definitions = base.dump(), translations = catalog.dump();
            auto source = take(I18n::load_definitions(std::as_bytes(std::span(definitions))));
            auto zh     = take(I18n::load_catalog(std::as_bytes(std::span(translations)), *source));
            return take(I18n::prepare_snapshot("zh-CN", {}, {source}, {zh}));
        }();
        grouped             = settings.grouped;
        filtering           = settings.filtering;
        favorite_properties = settings.favorite_properties;
        take(properties->set_table_state(settings.property_table));
        properties->set_locale_snapshot(grid_locale);
        take(properties->set_compact_layout(true, false));
        take(field_selector->set_editable(false));
        take(properties->set_palette(colors));
        group_fields  = command("GroupFields",
                                [this]
                                {
                                   grouped = true;
                                   update_property_view();
                                });
        sort_fields   = command("SortFields",
                                [this]
                                {
                                  grouped = false;
                                  update_property_view();
                                });
        filter_fields = command("FilterFields",
                                [this]
                                {
                                    filtering = !filtering;
                                    update_property_view();
                                });
        command("LocateField",
                [this]
                {
                    if (selected_field)
                    {
                        select_field(*selected_field, true);
                    }
                });
        update_property_view();
        list(references, "References");
        command("ToggleUses",
                [this]
                {
                    expanded_uses = !expanded_uses;
                    take(references->set_visibility(expanded_uses ? Visibility::Visible : Visibility::Collapsed));
                    if (selected_field)
                    {
                        take(count->set_text(str(expanded_uses ? "▾  " : "▸  ") + reference_caption));
                    }
                });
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
        auto replay = [this](bool forward)
        {
            if (candidate_saving() || !active)
            {
                return;
            }
            if (window.has_text_composition())
            {
                note("请先完成输入法组合");
                return;
            }
            const auto result = forward ? tabs.at(*active).editor->redo() : tabs.at(*active).editor->undo();
            if (!result)
            {
                note(result.error().message);
            }
        };
        undo = command("Undo",
                       [replay]
                       {
                           replay(false);
                       });
        redo = command("Redo",
                       [replay]
                       {
                           replay(true);
                       });
        actions.push_back({
            {"undo", "撤销", "Ctrl+Z"},
            undo,
            [replay]
            {
                replay(false);
             }
        });
        actions.push_back({
            {"redo", "重做", "Ctrl+Y"},
            redo,
            [replay]
            {
                replay(true);
             }
        });
        save  = command("Save", save_action, file_menu, "保存", "Ctrl+S");
        close = command("CloseTab", close_active, file_menu, "关闭文档", "Ctrl+W");
        command("Reload", refresh_action, file_menu, "刷新项目", "F5");
        back = command("Back", go_back, view_menu, "返回", "Alt+B");
        command("Definition", go_to, view_menu, "转到定义", "F12");
        discard     = command("Discard",
                              [this]
                              {
                              pending.push_back(
                                  [this]
                                  {
                                      dismiss(true);
                                  });
                              });
        cancel      = command("Cancel",
                              [this]
                              {
                             dismiss(false);
                              });
        auto commit = [this]
        {
            apply_field();
        };
        apply       = command("Apply", commit);
        write       = command("Write", commit);
        auto toggle = [this]
        {
            pending.push_back(
                [this]
                {
                    toggle_panel("properties");
                });
        };
        auto browse = [this]
        {
            pending.push_back(
                [this]
                {
                    toggle_panel("project");
                });
        };
        auto problem = [this]
        {
            pending.push_back(
                [this]
                {
                    next_problem();
                });
        };
        explorer       = command("Explorer", browse, view_menu, "项目文件", "Ctrl+B");
        inspect_button = command("Inspect", toggle, view_menu, "属性与绑定", "F9");
        symbols_button = command("Symbols",
                                 [this]
                                 {
                                     pending.push_back(
                                         [this]
                                         {
                                             toggle_panel("outline");
                                         });
                                 });
        command("Problems", problem, view_menu, "下一处问题", "F8");
        design_button = command(
            "Design",
            [this]
            {
                pending.push_back(
                    [this]
                    {
                        toggle_design();
                    });
            },
            view_menu, "设计画布", "Shift+F9");
        auto structure_command = [&](const char *name, StructureEdit edit)
        {
            return command(name,
                           [this, edit]
                           {
                               pending.push_back(
                                   [this, edit]
                                   {
                                       change_structure(edit);
                                   });
                           });
        };
        insert_node = structure_command("InsertNode", StructureEdit::Insert);
        delete_node = structure_command("DeleteNode", StructureEdit::Remove);
        move_up     = structure_command("MoveUp", StructureEdit::Up);
        move_down   = structure_command("MoveDown", StructureEdit::Down);
        take(links.add(structure->selection_changed.connect(
            [this](const std::vector<str> &keys)
            {
                std::vector<size_t> nodes;
                for (auto it = keys.rbegin(); it != keys.rend(); ++it)
                {
                    nodes.push_back(tree_rows.at(std::stoull(*it)).node);
                }
                pending.push_back(
                    [this, nodes = std::move(nodes)]() mutable
                    {
                        if (nodes.empty())
                        {
                            reveal_structure();
                            return;
                        }
                        auto primary = nodes.front();
                        selected     = std::move(nodes);
                        pick_design(primary, false, true);
                    });
            })));
        structure_command("CopyNode", StructureEdit::Copy);
        structure_command("PasteNode", StructureEdit::Paste);
        structure_command("ParentNode", StructureEdit::Parent);
        structure_command("DuplicateNode", StructureEdit::Duplicate);
        definition_button = structure_command("GoDefinition", StructureEdit::Definition);
        extract_button    = structure_command("ExtractNode", StructureEdit::Extract);
        structure_command("ApplyComponent", StructureEdit::ApplyInput);
        take(links.add(field_selector->selection_changed.connect(
            [this](const auto &choice)
            {
                if (!choice.empty())
                {
                    select_field(std::stoull(choice.front().key), true);
                }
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
        auto run = [this]
        {
            pending.push_back(
                [this]
                {
                    start_preview(false, true, false);
                });
        };
        auto stop = [this]
        {
            pending.push_back(
                [this]
                {
                    if (preview && preview->editing)
                    {
                        start_preview(false, true, true);
                    }
                    else
                    {
                        stop_preview("预览已停止");
                    }
                });
        };
        auto alternate = [this]
        {
            start_preview(true);
        };
        take(command(
                 "EditSession",
                 [this]
                 {
                     pending.push_back(
                         [this]
                         {
                             start_preview(false, true, true);
                         });
                 },
                 run_menu, "编辑", "Ctrl+F7", ShortcutPhase::BeforeControls)
                 ->set_enabled(!entry.empty()));
        canvas_pick_button = command(
            "PickElement",
            [this]
            {
                pending.push_back(
                    [this]
                    {
                        canvas_pick();
                    });
            },
            run_menu, "选择元素");
        take(canvas_pick_button->set_enabled(false));
        take(command("Preview", run, run_menu, "运行", "F7", ShortcutPhase::BeforeControls)
                 ->set_enabled(!entry.empty()));
        take(command("Alternate", alternate, run_menu, "预览 B", "F10", ShortcutPhase::BeforeControls)
                 ->set_enabled(!entry.empty()));
        stop_preview_button =
            command("StopPreview", stop, run_menu, "停止预览", "Shift+F7", ShortcutPhase::BeforeControls);
        take(stop_preview_button->set_enabled(false));
        Container *run_tools;
        named(run_tools, "RunTools");
        take(run_tools->set_visibility(candidate.empty() ? Visibility::Collapsed : Visibility::Visible));
        if (!candidate.empty())
        {
            run_session     = std::make_unique<Run>();
            auto &session   = *run_session;
            session.profile = fs::absolute(candidate);
            session.scope   = take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 1}));
            named(session.results, "Results");
            named(session.semantic, "SemanticResult");
            named(session.identity, "TestIdentity");
            named(session.visual, "VisualResult");
            named(session.preset, "SampleResult");
            named(session.thumbnail, "TestImage");
            named(session.status, "RunStatus");
            named(session.versions, "Versions");
            take(session.status->set_visibility(Visibility::Visible));
            session.build = command(
                "Build",
                [this]
                {
                    start_run(false);
                },
                run_menu, "构建并调试", "F11");
            session.test = command(
                "Test",
                [this]
                {
                    start_run(true);
                },
                run_menu, "运行回归", "F2");
            session.stop = command(
                "EndRun",
                [this]
                {
                    stop_run();
                },
                run_menu, "结束运行", "Shift+F11");
            session.rerun    = command("Rerun",
                                       [this]
                                       {
                                        start_run(true);
                                       });
            session.previous = command("PreviousSample",
                                       [this]
                                       {
                                           auto &r = *run_session;
                                           select_sample((r.selected + r.samples.size() - 1) % r.samples.size());
                                       });
            session.next     = command("NextSample",
                                       [this]
                                       {
                                       auto &r = *run_session;
                                       select_sample((r.selected + 1) % r.samples.size());
                                       });
            take(session.previous->set_enabled(false));
            take(session.next->set_enabled(false));
            command(
                "HideResults",
                [this]
                {
                    if (test_results.docked)
                    {
                        pending.push_back(
                            [this]
                            {
                                toggle_tool_panel(false);
                                take(run_session->results->set_visibility(Visibility::Collapsed));
                            });
                        return;
                    }
                    auto *panel = run_session->results;
                    take(panel->set_visibility(panel->visible() ? Visibility::Collapsed : Visibility::Visible));
                    report = true;
                },
                run_menu, "测试结果", "Ctrl+F2");
            session.compare = command(
                "Compare",
                [this]
                {
                    compare_visual();
                },
                run_menu, "比较视觉基线", "Shift+F2");
            run_note("构建并启动    " + Path {session.profile.native()}.filename());
            session.timer = take(app.runtime().scheduler()->schedule_every(
                std::chrono::milliseconds(150), PeriodicPolicy::FixedRateSkip, app.runtime().main_executor(),
                [this]
                {
                    poll_run();
                }));
        }
        take(run_menu->append_item(std::move(compile)));
        take(dock->append_item(std::move(project_pane)));
        take(dock->append_item(std::move(outline_pane)));
        take(dock->append_item(std::move(property_pane)));
        auto *shell = page.get();
        window.set_root(std::move(page));
        take(dynamic_cast<ContextMenu *>(shell->named("StructureMenu"))->attach_to(*structure));
        auto ask_menu = [&](const char *name, Control *control, str prompt, bool project = false)
        {
            auto *menu = dynamic_cast<ContextMenu *>(shell->named(name));
            const bool source_selection = std::string_view(name).compare("SourceAsk") == 0;
            auto  item = std::make_unique<MenuItem>();
            take(item->set_text("询问 Studio 助手"));
            take(item->header().set_style({.foreground = colors.text, .background = colors.surface}));
            take(links.add(item->clicked.connect(
                [this, prompt, project, source_selection]
                {
                    pending.push_back(
                        [this, prompt, project, source_selection]
                        {
                            ask_assistant(prompt, project, false, source_selection);
                        });
                })));
            if (control == properties)
            {
                // Capture the row before opening the menu moves keyboard focus.
                take(links.add(properties->input.connect(
                    [this, action = item.get()](const InputEvent &event)
                    {
                        if (event.kind == InputEvent::Kind::Context)
                        {
                            const auto path = properties->focused_path();
                            if (designing)
                            {
                                sync_attribute_focus();
                            }
                            else
                            {
                                sync_properties();
                            }
                            const auto field = source_property();
                            const bool match = !path.empty() &&
                                               (field ? path == field->name
                                                      : current_design() && attribute_index && path == attribute_name);
                            take(action->set_enabled(match));
                            take(action->set_text(match ? "询问 Studio 助手 · " + path : "请先选择属性行"));
                        }
                    })));
            }
            take(menu->append_item(std::move(item)));
#ifdef STUDIO_NATIVE_ASSISTANT
            auto direct = std::make_unique<MenuItem>();
            take(direct->set_text(source_selection ? "直接提问 · 发送源码选区" : "直接提问 · 发送当前上下文"));
            take(direct->header().set_style({.foreground = colors.text, .background = colors.surface}));
            take(links.add(direct->clicked.connect(
                [this, prompt, project, source_selection]
                {
                    pending.push_back(
                        [this, prompt, project, source_selection]
                        {
                            ask_assistant(prompt, project, true, source_selection);
                        });
                })));
            take(menu->append_item(std::move(direct)));
#endif
            if (control)
            {
                take(menu->attach_to(*control));
            }
            return menu;
        };
        inspector_ask =
            ask_menu("InspectorAsk", nullptr, "请结合项目诊断检查运行时选中的控件、布局与绑定，解释可能的异常。", true);
        ask_menu("BindAsk", bind_command, "选中控件的绑定从哪里读取数据？");
        ask_menu("EventAsk", event_command, "选中控件有哪些事件？当前事件调用了什么动作？");
        ask_menu("ThemeAsk", theme_command, "当前样式使用哪些主题资源？它们在哪里声明？");
        output_ask =
            ask_menu("OutputAsk", nullptr, "请结合项目诊断分析当前输出、异常和调用栈，指出出错位置和修复步骤。", true);
        if (run_session)
        {
            ask_menu("RunAsk", run_session->status, "请结合项目诊断分析构建候选、测试结果和运行时控件。", true);
        }
        source_ask = ask_menu("SourceAsk", nullptr, "请解释当前源码选区，指出相关定义和绑定。");
        take(links.add(files->input.connect(
            [this](const InputEvent &event)
            {
                if (event.kind == InputEvent::Kind::Context)
                {
                    const auto node = files->node_at(event.position);
                    const auto name = node ? project_file(*node) : str {};
                    if (!name.empty() && !name.ends_with('/') && (!active || index.files[*active].name != name))
                    {
                        pending.push_back(
                            [this, name]
                            {
                                open_local(name);
                            });
                    }
                }
            })));
        ask_menu("FileAsk", files, "当前文件在工程中承担什么职责？");
        ask_menu("PropertyAsk", properties, "属性");
        ask_menu("ToolboxAsk", toolbox, "工具箱");
        canvas_ask = ask_menu("CanvasAsk", nullptr, "请解释选中控件的布局、尺寸和父容器约束。");
        using namespace Docking;
        LayoutSplit tools {
            .axis     = Axis::Vertical,
            .children = {{"files", TabGroup {{"project"}, "project"}}, {"symbols", TabGroup {{"outline"}, "outline"}}},
            .weights  = {2,                                            3                                             }
        };
        LayoutSplit layout {
            .axis     = Axis::Horizontal,
            .children = {{"tools", std::move(tools)},
                         {"editors", TabGroup {.central = true}},
                         {"fields", TabGroup {{"properties"}, "properties"}}},
            .weights  = {21,                          46,         33        }
        };
        take(dock->set_layout_model({
            LayoutNode {"studio", std::move(layout)}
        }));
        workspace = take(DockWorkspace::create(app, window, *dock, "main",
                                               {.floating_presentation = DockFloatingPresentation::Overlay}));
        documents = std::make_unique<WorkbenchDocuments>(window, *workspace);
        take(links.add(documents->activated.connect(
            [this](const str &key)
            {
                for (const auto &[id, tab] : tabs)
                {
                    if (tab.item->key() == key && active != id)
                    {
                        pending.push_back(
                            [this, id, key]
                            {
                                if (tabs.contains(id) && documents->active() == key && active != id)
                                {
                                    open(id, {}, true);
                                }
                            });
                        break;
                    }
                }
            })));
        take(links.add(documents->confirmation_requested.connect(
            [this](const WorkbenchClosePrompt &prompt)
            {
                document_prompt = prompt;
                for (const auto &[id, tab] : tabs)
                {
                    if (tab.item->key() == prompt.key)
                    {
                        ask(id);
                        break;
                    }
                }
            })));
        take(links.add(documents->closed.connect(
            [this](const WorkbenchCloseResult &result)
            {
                auto found = std::ranges::find_if(tabs,
                                                  [&](const auto &entry)
                                                  {
                                                      return entry.second.key == result.key;
                                                  });
                if (found == tabs.end())
                {
                    return;
                }
                const auto id = found->first;
                if (result.status)
                {
                    removed(id, result.discarded);
                    if (close_batch)
                    {
                        ++batch_closed;
                    }
                }
                else
                {
                    if (result.prepared && closing_canvas && active == id &&
                        closing_canvas->revision == index.files[id].session.document()->revision())
                    {
                        sync_design_layout();
                        window.restore_focus(closing_canvas->focus);
                    }
                    if (close_batch)
                    {
                        ++batch_kept;
                    }
                    note(result.status.error().message);
                }
                closing_canvas.reset();
            })));
        take(links.add(documents->restored.connect(
            [this](const WorkbenchRestoreResult &result)
            {
                auto preset         = std::exchange(restoring_preset, {});
                restoring_workspace = false;
                if (!result.status)
                {
                    note("布局恢复失败    " + result.status.error().message);
                    return;
                }
                if (preset)
                {
                    select_view(preset->design, preset->full);
                    sync_panels();
                    const auto state = take(workspace->snapshot());
                    if (active && !state.hidden.contains(tabs.at(*active).key))
                    {
                        open(*active, {}, !canvas_only);
                    }
                    note("已恢复布局预设");
                    return;
                }
                std::vector<str> notes;
                restore_workspace_views(notes);
                sync_panels();
                const auto state     = take(workspace->snapshot());
                auto       preferred = std::ranges::find(index.files, settings.active, &File::name);
                if (preferred != index.files.end())
                {
                    auto id = size_t(preferred - index.files.begin());
                    if (tabs.contains(id) && !state.hidden.contains(tabs.at(id).key))
                    {
                        open(id, {}, true);
                    }
                }
                update_buttons();
                note(notes.empty() ? "已恢复工作区" : notes.front());
            })));
        auto tools_pane = std::make_unique<DockItem>();
        take(tools_pane->set_key("design-tools"));
        take(tools_pane->set_header("控件树与工具箱"));
        take(tools_pane->set_minimum({230, 240}));
        design_tools.destination = add<Border>(*tools_pane, {});
        take(workspace->register_item(std::move(tools_pane)));
        take(design_tools.slot->move_child(design_tools.content->id(), *design_tools.destination));
        take(workspace->move("main", {"design-tools"}, "main", {.group = "files"}, workspace->revision()));
        take(workspace->hide("main", {"design-tools"}));
#ifdef STUDIO_NATIVE_ASSISTANT
        native_assistant = std::make_unique<NativeAssistant>(
            app, window, *workspace, colors, entry.empty() ? Workspace::state_dir() / "assistant-home" : root,
            [this]
            {
                configure_assistant();
            },
            [this]
            {
                restart_assistant();
            });
#elif defined(STUDIO_ASSISTANT_BROWSER)
        assistant_panel = std::make_unique<AssistantPanel>(
            app, window, *workspace, *assistant_runtime,
            [this]
            {
                ask_assistant();
            },
            [this]
            {
                configure_assistant();
            },
            [this]
            {
                restart_assistant();
            });
#endif
        take(workspace->hide("main", {"properties"}));
        take(workspace->set_default_layout());
        take(links.add(workspace->changed.connect(
            [this](u64)
            {
                sync_panels();
                report = true;
            })));
        take(links.add(workspace->errors.connect(
            [this](const Error &error)
            {
                note(error.message);
            })));
        sync_panels();
        take(links.add(files->changed.connect(
            [this](const TreeNodeId &node)
            {
                const auto name = project_file(node);
                if (name.empty() || name.ends_with('/') || (active && index.files[*active].name == name))
                {
                    return;
                }
                pending.push_back(
                    [this, name]
                    {
                        open_local(name);
                    });
            })));
        take(links.add(files->activated.connect(
            [this](const TreeNodeId &node)
            {
                const auto name = project_file(node);
                if (name.empty() || name.ends_with('/'))
                {
                    return;
                }
                pending.push_back(
                    [this, name]
                    {
                        open_local(name);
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
        take(links.add(window.close_requested.connect(
            [this](WindowCloseRequest &request)
            {
                if (documents->busy() || close_batch)
                {
                    request.reject("文档操作尚未结束，请稍候");
                    return;
                }
                if (candidate_saving())
                {
                    request.reject("正在保存候选，请稍候");
                    return;
                }
                if (!allow_exit && std::ranges::any_of(index.files,
                                                       [](const File &file)
                                                       {
                                                           return file.session.document()->dirty();
                                                       }))
                {
                    request.reject("项目有未保存的修改");
                    ask({});
                    return;
                }
#ifdef STUDIO_ASSISTANT_BROWSER
                if (!assistant_panel->prepare_close(request))
                    return;
#endif
                if (!settings.file.empty())
                {
                    checkpoint.cancel();
                    save_workspace(false);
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
                    if (!closing && !exiting && !candidate_saving())
                    {
                        action();
                    }
                },
                ShortcutPhase::BeforeControls)));
        };
        auto tool_item = [&](MenuButton *menu, str title, str key, auto fn)
        {
            auto item = std::make_unique<MenuItem>();
            take(item->set_text(title));
            take(item->set_shortcut(key));
            auto action = [this, fn]
            {
                pending.push_back(fn);
            };
            take(links.add(item->clicked.connect(action)));
            take(menu->append_item(std::move(item)));
            actions.push_back({
                {title, title, key},
                nullptr,
                action
            });
            if (!key.empty())
            {
                shortcut(key, action);
            }
        };
        tool_item(view_menu, "组件与设计系统", "Ctrl+Alt+Y",
                  [this]
                  {
                      show_design_library();
                  });
        tool_item(view_menu, "场景画板", "Ctrl+Alt+S",
                  [this]
                  {
                      show_artboards();
                  });
        tool_item(view_menu, "布局诊断", "Ctrl+Alt+E",
                  [this]
                  {
                      show_layout_inspector();
                  });
        tool_item(view_menu, "限定视觉检查到当前选区", "",
                  [this]
                  {
                      set_visual_region();
                  });
        tool_item(view_menu, "清除视觉检查范围", "",
                  [this]
                  {
                      visual_region.reset();
                      note("已清除视觉检查范围");
                  });
        tool_item(file_menu, "审阅助手候选", "",
                  [this]
                  {
                      if (!candidate_saving())
                      {
                          show_candidate();
                      }
                  });
        tool_item(run_menu, "预览诊断", "",
                  [this]
                  {
                      show_preview_diagnostics();
                  });
        tool_item(view_menu, "助手供应商设置…", "",
                  [this]
                  {
                      configure_assistant();
                  });
        tool_item(view_menu, "重启助手", "",
                  [this]
                  {
                      restart_assistant();
                  });
        auto close_project = std::make_unique<MenuItem>();
        take(close_project->set_text("关闭项目"));
        take(close_project->set_automation_id("CloseProject"));
        take(close_project->set_enabled(!entry.empty()));
        take(links.add(close_project->clicked.connect(
            [this]
            {
                pending.push_back(
                    [this]
                    {
                        start_page = !dark;
                        app.request_close();
                    });
            })));
        take(file_menu->append_item(std::move(close_project)));
        tool_item(view_menu, "项目查找", "Ctrl+Shift+F",
                  [this]
                  {
                      auto hits = std::make_shared<std::map<str, Position>>();
                      take(palette->set_source(
                          [this, hits]
                          {
                              hits->clear();
                              std::vector<PaletteCommand> options;
                              const auto                 &query = palette->query_box().buffer().text();
                              if (query.empty())
                              {
                                  return options;
                              }
                              for (size_t i = 0; i < index.files.size(); ++i)
                              {
                                  auto       &file = index.files[i];
                                  const auto &doc  = *file.session.document();
                                  const auto &text = doc.text();
                                  size_t      row = 1, start = 0;
                                  while (start < text.size())
                                  {
                                      auto at = text.find(query, start);
                                      if (at == str::npos)
                                      {
                                          break;
                                      }
                                      row += std::count(text.begin() + start, text.begin() + at, '\n');
                                      auto end   = std::min(text.size(), text.find_first_of("\r\n", at));
                                      auto begin = text.rfind('\n', at);
                                      begin      = begin == str::npos ? 0 : begin + 1;
                                      auto id    = std::format("{}.{}.{}", i, doc.revision(), at);
                                      hits->emplace(id, Position {
                                                            i,
                                                            {at, at + query.size()}
                                      });
                                      auto label = end - begin > 512 ? query : text.substr(begin, end - begin);
                                      std::ranges::replace(label, '\t', ' ');
                                      options.push_back({id, label, std::format("{}    第 {} 行", file.name, row)});
                                      if (options.size() == 128)
                                      {
                                          return options;
                                      }

                                      start = end;
                                  }
                              }
                              return options;
                          },
                          [this, hits](const str &id) -> Status
                          {
                              const auto pos = hits->at(id);
                              pending.push_back(
                                  [this, pos]
                                  {
                                      if (active)
                                      {
                                          auto *editor = tabs.at(*active).editor;
                                          history.push_back({
                                              {*active, {}},
                                              index.files[*active].session.document()->revision(),
                                              editor->buffer().selection(),
                                              editor->text_scroll()
                                          });
                                      }
                                      open(pos.file, pos.range, true);
                                  });
                              return {};
                          }));
                      take(palette_title->set_text("项目查找    ·    区分大小写，前 128 行"));
                      take(palette->set_query(""));
                      take(suggestions->open_from(*popup_anchor));
                      window.focus(palette->query_box().id());
                      note("项目查找");
                  });
        tool_item(view_menu, "项目正则替换", "Ctrl+Shift+H",
                  [this]
                  {
                      project_center("@replace");
                  });
        tool_item(file_menu, "项目中心与发布", "Ctrl+Alt+P",
                  [this]
                  {
                      show_home();
                  });
        tool_item(view_menu, "控件检查与追踪", "Ctrl+Shift+I",
                  [this]
                  {
                      show_inspector();
                  });
        tool_item(view_menu, "资源与译文", "Ctrl+R",
                  [this]
                  {
                      browse_resources();
                  });
        tool_item(view_menu, "停靠或归还工具箱与控件树", "Ctrl+Alt+G",
                  [this]
                  {
                      toggle_tool_panel(true);
                  });
        if (run_session)
        {
            tool_item(view_menu, "停靠或归还测试结果", "Ctrl+Alt+Y",
                      [this]
                      {
                          toggle_tool_panel(false);
                      });
        }
        for (auto [title, key, operation] : {
                 std::tuple {"折叠或展开代码", "Ctrl+M",       "fold"       },
                 {"增加缩进",       "Ctrl+I",       "indent"     },
                 {"减少缩进",       "Ctrl+Shift+J", "outdent"    },
                 {"跳到配对括号",   "Ctrl+K",       "match"      },
                 {"格式化源码",     "Ctrl+Alt+F",   "format"     },
                 {"静态诊断",       "Ctrl+Alt+N",   "diagnostics"},
                 {"修复组件导入",   "Ctrl+Alt+M",   "import"     },
                 {"组件引用",       "Ctrl+Alt+Q",   "references" },
                 {"跨页重命名",     "Ctrl+Shift+R", "rename"     }
        })
        {
            auto run = [this, operation]
            {
                pending.push_back(
                    [this, operation]
                    {
                        edit_source(operation);
                    });
            };
            shortcut(key, run);
            actions.push_back({
                {operation, title, key},
                nullptr,
                run
            });
        }
        auto reset = std::make_unique<MenuItem>();
        take(reset->set_text("还原默认布局"));
        take(links.add(reset->clicked.connect(
            [this]
            {
                pending.push_back(
                    [this]
                    {
                        auto layout = workspace->reset_layout();
                        if (!layout)
                        {
                            note(layout.error().message);
                        }
                        else if (active)
                        {
                            grouped   = true;
                            filtering = false;
                            if (!designing)
                            {
                                update_property_view();
                            }
                            open(*active, {}, true);
                        }
                    });
            })));
        take(view_menu->append_item(std::move(reset)));
#ifdef STUDIO_PROJECT_TOOL
        tool_item(view_menu, "询问 Studio 助手", "Ctrl+Alt+H",
                  [this]
                  {
                      ask_assistant();
                  });
        auto center = std::make_unique<MenuItem>();
        take(center->set_text("高级源码工具"));
        take(center->set_shortcut("Ctrl+Shift+E"));
        take(links.add(center->clicked.connect(
            [this]
            {
                project_center();
            })));
        take(file_menu->append_item(std::move(center)));
        shortcut("Ctrl+Shift+E",
                 [this]
                 {
                     project_center();
                 });
#endif
        for (auto name : {"QuickFile", "QuickCommand", "QuickLayout", "CanvasView", "SplitView", "CodeView",
                          "CanvasMode", "PreviewDiagnosticsButton"})
        {
            auto *tip = dynamic_cast<ToolTip *>(shell->named(str(name) + "Tip"));
            take(tip->attach_to(*shell->named(name)));
        }
        for (auto [name, kind, key] : {
                 std::tuple {"Library",    Options::Controls,   "Ctrl+Alt+L"},
                 {"Components", Options::Components, "Ctrl+Alt+K"},
                 {"Data",       Options::Data,       "Ctrl+Alt+D"}
        })
        {
            auto *button = dynamic_cast<Button *>(shell->named(name));
            auto *tip    = dynamic_cast<ToolTip *>(shell->named(str(name) + "Tip"));
            take(tip->attach_to(*button));
            auto action = [this, kind]
            {
                pending.push_back(
                    [this, kind]
                    {
                        if (!active)
                        {
                            return;
                        }
                        if (!designing)
                        {
                            select_view(true, false);
                        }
                        sync_design();
                        design_options(kind);
                    });
            };
            take(button->set_pointer_focus(false));
            take(links.add(button->clicked.connect(action)));
            shortcut(key, action);
            actions.push_back({
                {name,
                 kind == Options::Controls ? "控件库"
                 : kind == Options::Data   ? "设计数据"
                                           : "项目组件",
                 key},
                button,
                action
            });
        }
        tool_item(view_menu, "选区属性操作", "Ctrl+Alt+A",
                  [this]
                  {
                      if (!current_design())
                      {
                          note("请先选择画布控件");
                          return;
                      }
                      design_options(Options::Properties);
                  });
        for (auto mode : {str("设计"), str("代码"), str("调试")})
        {
            auto change_layout = [this, mode]
            {
                if (!active)
                {
                    return;
                }
                select_view(mode == "设计", false);
                for (auto key : {str("project"), str("outline"), str("properties")})
                {
                    const bool show = key == "project" || (mode == "设计" && key == "outline") ||
                                      (mode != "代码" && key == "properties");
                    if (!workspace->snapshot()->hidden.contains(key) != show)
                    {
                        toggle_panel(key);
                    }
                }
                if (mode == "调试")
                {
                    show_inspector();
                }
                else
                {
                    if (dock->item("inspector"))
                    {
                        if (auto hidden = workspace->hide("main", {"inspector"}); !hidden)
                        {
                            note(hidden.error().message);
                            return;
                        }
                    }
                    open(*active, {}, true);
                }
                note(mode + "布局");
            };
            tool_item(view_menu, mode + "布局", "", change_layout);
            actions.push_back({
                {"layout." + mode, mode + "布局", "工作台"},
                nullptr,
                change_layout
            });
        }
        for (auto side :
             {std::optional<Side> {Side::Right}, std::optional<Side> {Side::Bottom}, std::optional<Side> {}})
        {
            tool_item(view_menu,
                      side == Side::Right ? "向右拆分文档"
                      : side              ? "向下拆分文档"
                                          : "移回主文档组",
                      side == Side::Right ? "Ctrl+Alt+R"
                      : side              ? "Ctrl+Alt+B"
                                          : "Ctrl+Alt+J",
                      [this, side]
                      {
                          if (!active)
                          {
                              return;
                          }
                          if (side && tabs.size() < 2)
                          {
                              note("拆分前请先打开第二个文档");
                              return;
                          }
                          auto id     = *active;
                          auto result = workspace->move("main", {tabs.at(id).item->key()}, "main",
                                                        {.group = "editors", .side = side}, workspace->revision());
                          if (!result)
                          {
                              note(result.error().message);
                              return;
                          }
                          open(id, {}, true);
                          note(side ? "文档已拆分" : "已移回主文档组");
                      });
        }
        for (auto slot : {str("自定义一"), str("自定义二"), str("自定义三")})
        {
            for (auto op : {str("应用"), str("保存"), str("删除")})
            {
                actions.push_back({
                    {"layout." + op + slot, op + slot, "工作区布局"},
                    nullptr,
                    [this, slot, op]
                    {
                        if (!active)
                        {
                            return;
                        }
                        if (op == "保存")
                        {
                            auto snapshot = workspace->snapshot();
                            if (!snapshot)
                            {
                                note(snapshot.error().message);
                                return;
                            }
                            presets[slot] = {std::move(*snapshot), designing, canvas_only};
                        }
                        else if (op == "删除")
                        {
                            presets.erase(slot);
                        }
                        else
                        {
                            auto &layout   = presets.at(slot);
                            auto  restored = documents->restore(layout.dock);
                            if (!restored)
                            {
                                note(restored.error().message);
                                return;
                            }
                            restoring_preset = layout;
                            return;
                        }
                        note(slot + "已" + op);
                     }
                });
            }
        }
        tool_item(file_menu, "固定或取消固定文档", "Ctrl+Alt+T",
                  [this]
                  {
                      if (!active)
                      {
                          return;
                      }
                      auto &tab  = tabs.at(*active);
                      tab.pinned = !tab.pinned;
                      take(tab.item->set_can_close(!tab.pinned));
                      update_buttons();
                      note(tab.pinned ? "文档已固定" : "已取消固定");
                  });
        tool_item(file_menu, "关闭其他未修改文档", "Ctrl+Alt+W",
                  [this]
                  {
                      if (!active)
                      {
                          return;
                      }
                      std::vector<size_t> ids;
                      for (const auto &[id, tab] : tabs)
                      {
                          if (id != *active)
                          {
                              ids.push_back(id);
                          }
                      }
                      close_documents(std::move(ids));
                  });
        tool_item(run_menu, "运行取样", "Ctrl+Shift+F10",
                  [this]
                  {
                      show_console();
                      if (console.output)
                      {
                          console_action("运行取样");
                      }
                  });
        tool_item(run_menu, "项目问题列表", "Ctrl+Shift+M",
                  [this]
                  {
                      show_issues();
                  });
        tool_item(run_menu, "调试逐过程", "Ctrl+F11",
                  [this]
                  {
                      console_action("越过");
                  });
        tool_item(file_menu, "构建、输出与动作调试", "Ctrl+Alt+O",
                  [this]
                  {
                      show_console();
                  });
        tool_item(file_menu, "关闭右侧未修改文档", "Ctrl+Alt+X",
                  [this]
                  {
                      close_group(true);
                  });
        tool_item(file_menu, "关闭全部未修改文档", "Ctrl+Shift+W",
                  [this]
                  {
                      close_group(false);
                  });
        tool_item(file_menu, "查看磁盘差异", "Ctrl+Alt+V",
                  [this]
                  {
                      disk_changes(false);
                  });
        tool_item(file_menu, "从磁盘重载当前文档", "Ctrl+Alt+U",
                  [this]
                  {
                      disk_changes(true);
                  });
        for (auto name : {"QuickFile", "QuickCommand", "QuickLayout"})
        {
            auto action = [this, name]
            {
                quick_open(name);
            };
            auto *button = dynamic_cast<Button *>(shell->named(name));
            take(button->set_pointer_focus(false));
            take(links.add(button->clicked.connect(action)));
            if (str(name) != "QuickLayout")
            {
                shortcut(str(name) == "QuickFile" ? "Ctrl+P" : "Ctrl+Shift+P", action);
            }
        }
        shortcut("Ctrl+Q",
                 [this]
                 {
                     app.request_close();
                 });
        shortcut("Ctrl+F6",
                 [this]
                 {
                     step_attribute(false);
                 });
        shortcut("Shift+F6",
                 [this]
                 {
                     step_attribute(true);
                 });
        shortcut("F6",
                 [this]
                 {
                     if (inspecting && designing && dock->item("properties")->visible())
                     {
                         if (search_attribute->focused() && attribute_index)
                         {
                             pending_attribute_focus = attribute_name;
                         }
                         else
                         {
                             window.focus(search_attribute->id());
                         }
                         return;
                     }
                     if (inspecting && properties->visible())
                     {
                         window.focus(field_selector->focused() && active ? tabs.at(*active).editor->id()
                                                                          : field_selector->id());
                         return;
                     }
                     if (files->focused() && outlining && outline->visible())
                     {
                         window.focus(outline->id());
                     }
                     else if ((files->focused() || outline->focused()) && active)
                     {
                         window.focus(tabs.at(*active).editor->id());
                     }
                     else if (browsing && files->visible())
                     {
                         window.focus(files->id());
                     }
                     else if (outlining && outline->visible())
                     {
                         window.focus(outline->id());
                     }
                     else
                     {
                         pending.push_back(
                             [this]
                             {
                                 toggle_panel("project");
                             });
                     }
                 });
        if (verbose)
        {
            const bool measure = std::getenv("STUDIO_FRAME_TIMINGS") != nullptr;
            take(links.add(window.presented.connect(
                [this, measure](const FrameStatistics &frame)
                {
                    if (measure)
                    {
                        const auto us = [](Duration d)
                        {
                            return std::chrono::duration_cast<std::chrono::microseconds>(d).count();
                        };
                        std::cout << std::format("timing {} {} {} {} {} {} {} {} {} {} {}\n", frame.submitted,
                                                 int(frame.size.x), int(frame.size.y), int(frame.recorded_commands),
                                                 us(frame.frame_duration), us(frame.timings.setup),
                                                 us(frame.timings.layout), us(frame.timings.record),
                                                 us(frame.timings.render), us(frame.timings.swap),
                                                 us(frame.timings.accept))
                                  << std::flush;
                    }
                    // A matching query can still have pending layout. Only report it after presentation.
                    if (std::exchange(report_palette, false) && suggestions->is_open())
                    {
                        const auto &query = palette->query_box().buffer().text();
                        std::cout << "palette_bytes=" << query.size() << " selected=" << !palette->current_key().empty()
                                  << std::endl;
                    }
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
                        std::cout << " panel=" << (designing ? attribute_label : detail)->text() << " "
                                  << (designing ? attribute_status : count)->text();
                    }
                    if (designing)
                    {
                        std::cout << " design=" << design_node << " " << design_status->text() << " nodes="
                                  << (active && index.files[*active].session.document()->snapshot()
                                          ? index.files[*active].session.document()->snapshot()->nodes.size()
                                          : 0)
                                  << " multi=" << selected.size() << " mode=" << (canvas_only ? "canvas" : "split")
                                  << " zoom=" << viewport->zoom() << " view=" << viewport->scroll().x << ","
                                  << viewport->scroll().y;
                    }
                    if (run_session)
                    {
                        if (run_session->results->visible())
                        {
                            std::cout << " results=" << run_session->semantic->text() << " "
                                      << run_session->identity->text() << " " << run_session->visual->text() << " "
                                      << run_session->preset->text();
                        }
                        std::cout << " run=" << run_session->status->text() << " " << run_session->versions->text();
                    }
                    if (preview)
                    {
                        std::cout << " preview_pid=" << preview->child.id();
                    }
                    std::cout << " type=" << document_type->text() << " mode=" << document_mode->text()
                              << " caret_visible=" << (caret_info->visibility() == Visibility::Visible);
                    std::cout << " panels=" << (files->visible() ? "P" : "-") << (outline->visible() ? "O" : "-")
                              << (dock->item("properties")->visible() ? "I" : "-");
                    std::cout << " " << summary->text() << " " << status->text() << " " << question->text() << " "
                              << runtime->text() << " " << preview_status->text() << std::endl;
                })));
        }
        refresh_files();
        if (entry.empty())
        {
            update_buttons();
            for (auto *name : {"Design", "Problems", "Inspect", "Reload", "Definition", "Explorer", "Symbols"})
            {
                auto *control = shell->named(name);
                if (control)
                {
                    take(control->set_enabled(false));
                }
            }
            take(workspace->hide("main", {"outline"}));
            take(workspace->hide("main", {"project"}));
            show_home();
            note("欢迎使用 Simple Studio    Ctrl+Shift+I  打开控件检查器");
            return;
        }
        presets = settings.presets;
        std::vector<str> restoration_notes;
        std::vector<str> skipped_documents;
        if (settings.layout)
        {
            restoring_workspace = true;
            for (const auto &name : settings.documents)
            {
                if (std::ranges::find(index.files, name, &File::name) == index.files.end())
                {
                    open_local(name);
                }
                auto doc = std::ranges::find(index.files, name, &File::name);
                if (doc != index.files.end())
                {
                    const auto id = size_t(doc - index.files.begin());
                    open(id);
                    if (tabs.contains(id) && settings.pinned.contains(name))
                    {
                        tabs.at(id).pinned = true;
                        take(tabs.at(id).item->set_can_close(false));
                    }
                    if (tabs.contains(id))
                    {
                        continue;
                    }
                }
                skipped_documents.push_back("已跳过无法恢复的文档：" + name);
            }
            if (settings.console_open)
            {
                show_console();
            }
            auto current = std::ranges::find(index.files, settings.active, &File::name);
            if (settings.results_open && run_session)
            {
                toggle_tool_panel(false);
            }
            if (current != index.files.end())
            {
                open(current - index.files.begin());
            }
            else if (!active && !settings.documents.empty())
            {
                open(0);
            }
        }
        else
        {
            open(0);
            window.focus(designing ? structure->id() : files->id());
        }
        if (settings.layout)
        {
            recent_files = settings.recent;
        }
        if (!settings.file.empty())
        {
            restore_workspace_drafts(restoration_notes);
        }
        if (settings.layout)
        {
            take(documents->restore(*settings.layout));
        }
        else
        {
            restore_workspace_views(restoration_notes);
        }
        restoration_notes.insert(restoration_notes.end(), skipped_documents.begin(), skipped_documents.end());
        if (!restoration_notes.empty())
        {
            str message;
            for (size_t i = 0; i < restoration_notes.size(); ++i)
            {
                if (message.size() + restoration_notes[i].size() + 1 > 3900)
                {
                    message += std::format("\n另有 {} 项恢复提示（列表过长）", restoration_notes.size() - i);
                    break;
                }
                message += (message.empty() ? "" : "\n") + restoration_notes[i];
            }
            take(recovery_notice->set_text(std::move(message)));
            take(recovery_notice->set_visibility(Visibility::Visible));
        }
        serve_assistant();
    }

    SubProcessOptions Workbench::project_command(std::vector<str> args)
    {
#ifdef STUDIO_PROJECT_TOOL
        SubProcessOptions options;
        auto              directory = take(current_module_path()).parent();
        auto              tool      = str {STUDIO_PROJECT_TOOL};
        options.executable          = Path {STUDIO_PYTHON};
        if (fs::u8path(directory.path()) != fs::u8path(STUDIO_BUILD_DIR))
        {
#ifdef _WIN32
            options.executable = directory / "python.exe";
            if (!fs::is_regular_file(fs::u8path(options.executable.path())))
            {
                note("安装目录缺少 python.exe");
                return {};
            }
#else
            options.executable = Path {"/usr/bin/python3"};
#endif
            tool = (directory / "tools" / "studio_project.py").path();
            if (!fs::is_regular_file(fs::u8path(tool)))
            {
                note("安装目录缺少 tools/studio_project.py");
                return {};
            }
        }
        options.arguments = {"-X", "utf8", "-B", tool};
        options.arguments.insert(options.arguments.end(), args.begin(), args.end());
        options.environment = {
            {"STUDIO_BUILD", directory.path()},
            {"STUDIO_LIGHT", dark ? "0" : "1"},
            {"PYTHONUTF8",   "1"             }
        };
        return options;
#else
        return {};
#endif
    }

    void Workbench::toggle_tool_panel(bool tools)
    {
        auto     &panel = tools ? design_tools : test_results;
        const str key   = tools ? "design-tools" : "test-results";
        if (window.has_text_composition())
        {
            note("请先完成输入法组合");
            return;
        }
        if (panel.docked)
        {
            take(workspace->hide("main", {key}));
            note(tools ? "已收起控件树与工具箱" : "测试结果已归还底栏");
            return;
        }
        if (tools)
        {
            select_view(true, false);
            if (!designing)
            {
                return;
            }
        }
        else
        {
            if (canvas_only)
            {
                select_view(true, false);
            }
            take(run_session->results->set_visibility(Visibility::Visible));
        }
        if (!panel.destination)
        {
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key(key));
            take(pane->set_header("测试结果"));
            take(pane->set_can_float(false));
            take(pane->set_can_auto_hide(false));
            take(pane->set_minimum({600, 140}));
            auto *scroll      = add<ScrollView>(*pane, {});
            panel.destination = add<Border>(*scroll, {.min_width = 840, .min_height = 138, .flex = 1});
            take(workspace->register_item(std::move(pane)));
            auto result =
                workspace->move("main", {key}, "main", {.side = Docking::Side::Bottom}, workspace->revision());
            if (!result)
            {
                note(result.error().message);
            }
        }
        else
        {
            take(workspace->show(key));
        }
        take(dock->select(key));
        note(tools ? "工具箱与控件树已停靠" : "测试结果已停靠");
    }

    void Workbench::show_inspector()
    {
        if (canvas_only)
        {
            select_view(true, false);
        }
        if (!inspector_pane)
        {
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key("inspector"));
            take(pane->set_minimum({720, 420}));
            take(pane->set_header("控件检查与追踪"));
            inspector_pane = pane.get();
            build_inspector();
            take(workspace->register_item(std::move(pane)));
            take(inspector_ask->attach_to(*inspector_pane));
        }
        take(workspace->show("inspector"));
        take(dock->select("inspector"));
        pending.push_back(
            [this]
            {
                if (inspector_pane->visible())
                {
                    window.focus(inspector_focus->id());
                }
            });
        note("控件检查器    帧分析、输入与布局追踪");
    }

    void Workbench::open_project_at(str directory)
    {
        SubProcess child;
        auto       options = project_command({"design", directory});
        if (auto started = child.start(std::move(options)); !started)
        {
            note(started.error().message);
            return;
        }
        take(child.detach_checked());
        if (entry.empty())
        {
            app.request_close();
        }
        else
        {
            take(workspace->remove_item("home"));
        }
    }

    void Workbench::show_home()
    {
        if (canvas_only)
        {
            select_view(true, false);
        }
        if (!dock->item("home"))
        {
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key("home"));
            take(pane->set_minimum({620, 390}));
            take(pane->set_header("项目中心"));
            take(pane->set_can_close(!entry.empty()));
            auto *scroll  = add<ScrollView>(*pane,
                                            {
                                                .padding = {32, 36},
                                                .flex    = 1
            });
            auto *content = add<Container>(
                *scroll, {.min_width = 540, .gap = 12, .max_width = 760, .horizontal_alignment = Alignment::Center},
                Flow::Column);
            auto button = [&](Container &parent, str caption, bool primary, auto action)
            {
                auto *b    = add<Button>(parent, {.height = 36, .min_width = 0, .padding = 6, .flex = 1});
                auto  text = std::make_unique<TextBlock>(caption);
                text->set_wrap(false);
                take(text->set_hit_test_visible(false));
                take(text->set_layout(
                    {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
                b->set_semantics(caption, Role::Button);
                take(b->set_content(std::move(text)));
                take(apply_fluent_button(*b, colors, primary));
                take(links.add(b->clicked.connect(action)));
                return b;
            };
            label(*content, entry.empty() ? "打开或创建项目" : "项目中心", colors.text, 24, 650, {.height = 44});
            label(*content, "项目目录", colors.secondary_text);
            auto *row = add<Container>(*content, {.height = 36, .gap = 8}, Flow::Grid);
            take(row->set_grid_columns({GridTrack::star(), GridTrack::pixels(88), GridTrack::pixels(116)}));
            auto *path = add<TextBox>(*row, {.height = 36, .min_width = 0, .padding = 6});
            take(path->set_style({.background = colors.canvas, .border = colors.border, .border_width = 1}));
            path->set_semantics("项目目录", Role::TextBox);
            take(path->set_automation_id("ProjectDirectory"));
            if (!entry.empty())
            {
                take(path->set_text(Path {root.native()}.path()));
            }
            auto open = [this, path]
            {
                str             dir(path->buffer().text());
                std::error_code ec;
                const auto      folder = fs::u8path(dir);
                if (!fs::is_regular_file(folder / "app.json", ec))
                {
                    note("请选择包含 app.json 的项目目录");
                    return;
                }
                if (fs::is_regular_file(folder / "assets.json", ec) && !fs::is_regular_file(folder / "studio.json", ec))
                {
                    note("完整工程缺少 studio.json，请先迁移项目配置");
                    return;
                }
                open_project_at(dir);
            };
            auto browse = [this, path](bool open_after)
            {
                pending.push_back(
                    [this, path, open_after]
                    {
                        if (folder_request.value)
                        {
                            return;
                        }
                        Platform::SystemFileSelection request;
                        request.kind           = FileDialogKind::OpenFolder;
                        request.title          = "选择项目目录";
                        auto            folder = fs::u8path(path->buffer().text());
                        std::error_code ec;
                        if (folder.is_absolute())
                        {
                            if (!fs::is_directory(folder, ec))
                            {
                                folder = folder.parent_path();
                            }
                            if (fs::is_directory(folder, ec))
                            {
                                request.current_folder = Path {folder.native()}.path();
                            }
                        }
                        auto result = window.select_file(std::move(request));
                        if (!result)
                        {
                            note("无法打开目录选择器，请手动输入路径    " + result.error().message);
                            return;
                        }
                        folder_request       = *result;
                        open_selected_folder = open_after;
                    });
            };
            take(links.add(window.file_selection_finished.connect(
                [this, path, open](const auto &finished)
                {
                    if (finished.id != folder_request)
                    {
                        return;
                    }
                    folder_request = {};
                    if (!finished.result)
                    {
                        note("目录选择失败，请手动输入路径    " + finished.result.error().message);
                    }
                    else if (finished.result->outcome == FileDialogOutcome::Selected)
                    {
                        take(path->set_text(finished.result->paths.front()));
                        if (open_selected_folder)
                        {
                            open();
                        }
                        else
                        {
                            note("已选择项目目录");
                        }
                    }
                })));
            button(*row, "浏览…", false,
                   [browse]
                   {
                       browse(false);
                   });
            button(*row, "打开项目", true,
                   [path, browse, open]
                   {
                       if (path->buffer().text().empty())
                       {
                           browse(true);
                           return;
                       }
                       open();
                   });
            label(*content, "在上方指定的空目录中新建", colors.secondary_text, 14, 500,
                  {
                      .padding = {0, 10, 0, 0}
            });
            auto *create = add<Container>(*content, {.height = 38, .gap = 8}, Flow::Row);
            for (str kind : {"python", "lua", "native", "mixed"})
            {
                button(
                    *create,
                    kind == "python"   ? "Python"
                    : kind == "lua"    ? "Lua"
                    : kind == "native" ? "C++"
                                       : "混合工程",
                    false,
                    [this, path, kind]
                    {
                        str dir(path->buffer().text());
                        if (dir.empty())
                        {
                            note("请填写新项目目录");
                            return;
                        }
                        start_tool(
                            "新建工程",
                            [options = project_command({"new", dir, kind, "blank", "--apply"})](StopToken stop) mutable
                            {
                                return run_tool(std::move(options), "新建工程", stop);
                            },
                            [this, dir](Result<str> r)
                            {
                                if (r)
                                {
                                    open_project_at(dir);
                                }
                                else
                                {
                                    note(r.error().message);
                                }
                            });
                    });
            }
            auto *tools = add<Container>(*content, {.height = 38, .gap = 8}, Flow::Row);
            button(*tools, "控件检查与追踪", false,
                   [this]
                   {
                       pending.push_back(
                           [this]
                           {
                               show_inspector();
                           });
                   });
            if (!entry.empty())
            {
                button(*tools, "项目配置与发布", false,
                       [this]
                       {
                           project_center();
                       });
                button(*tools, "打包当前项目", true,
                       [this]
                       {
                           if (std::ranges::any_of(index.files,
                                                   [](auto &f)
                                                   {
                                                       return f.session.document()->dirty();
                                                   }))
                           {
                               note("请先保存草稿");
                               return;
                           }
                           start_tool("打包",
                                      [options = project_command({"pack", Path {root.native()}.path()})](
                                          StopToken stop) mutable
                                      {
                                          return run_tool(std::move(options), "打包", stop);
                                      });
                       });
            }
            label(*content, "最近项目", colors.text, 17, 600,
                  {
                      .padding = {0, 12, 0, 0}
            });
            auto recent  = nlohmann::json::parse(std::ifstream(Workspace::state_dir() / "recent.json"), nullptr, false);
            size_t shown = 0;
            if (recent.is_array())
            {
                for (const auto &item : recent)
                {
                    if (!item.is_string())
                    {
                        continue;
                    }
                    auto dir = item.get<str>();
                    if (!fs::is_regular_file(fs::u8path(dir) / "app.json"))
                    {
                        continue;
                    }
                    auto *line = add<Container>(*content, {.height = 42, .gap = 12}, Flow::Grid);
                    take(line->set_grid_columns({GridTrack::star(), GridTrack::pixels(92)}));
                    auto *text = label(*line, Path {fs::u8path(dir).filename().native()}.path(), colors.text, 15, 500,
                                       {.min_width = 0, .flex = 4, .vertical_alignment = Alignment::Center});
                    text->set_scroll_on_overflow(true);
                    button(*line, "打开", false,
                           [this, dir]
                           {
                               open_project_at(dir);
                           });
                    if (++shown == 6)
                    {
                        break;
                    }
                }
            }
            if (!shown)
            {
                label(*content, "打开或创建项目后，会在这里列出。", colors.secondary_text, 14);
            }
            take(workspace->register_item(std::move(pane)));
        }
        take(workspace->show("home"));
        take(dock->select("home"));
        note("项目中心    打开、创建与最近项目");
    }

    void Workbench::ask_assistant(str prompt, bool project, bool send, bool source_selection)
    {
#ifdef STUDIO_PROJECT_TOOL
        nlohmann::json context = nlohmann::json::object();
        if (active && !project)
        {
            const auto &file = index.files[*active];
            if (file.page())
            {
                context["file"]     = file.name;
                context["revision"] = file.session.document()->revision();
                context["dirty"]    = file.session.document()->dirty();
            }
            auto source_field = prompt == "属性" ? source_property() : std::nullopt;
            if (source_field || (current_design() && design_node))
            {
                auto        source   = file.session.document()->snapshot();
                const auto &node     = source->nodes.at((source_field ? *grid_node : design_node) - 1);
                context["type"]      = node.type;
                context["name"]      = node.name;
                context["id"]        = node.id;
                context["component"] = node.component;
                if (node.parent)
                {
                    const auto &parent = source->nodes.at(node.parent - 1);
                    context["parent"]  = {
                        {"type", parent.type},
                        {"name", parent.name}
                    };
                }
                NodeId layout_target {};
                if (prompt == "属性" && (source_field || attribute_index))
                {
                    const auto &field   = source_field ? *source_field : attributes[*attribute_index];
                    context["property"] = {
                        {"name",          field.name                         },
                        {"group",         field.group                        },
                        {"mixed",         field.mixed                        },
                        {"localCount",    field.local                        },
                        {"selectedCount", source_field ? 1u : selected.size()},
                        {"locked",        field.locked                       }
                    };
                    if (!source_field && field.group == "布局" && !field.locked && selected.size() == 1 &&
                        !file.session.document()->dirty() && canvas_ready && mounted.contains(design_node))
                    {
                        layout_target = mounted.at(design_node);
                    }
                    prompt = "当前属性 " + field.name + " 的值来自哪里？为什么可能没有生效？";
                }
                for (const auto &property : node.properties)
                {
                    context["properties"].push_back(property.name);
                }
                for (const auto &event : node.events)
                {
                    context["events"].push_back(event.name);
                }
                if (auto info = describe_ui_control(TypeDB::instance().snapshot(), node.type))
                {
                    auto &catalog     = context["catalog"];
                    catalog["events"] = info->events;
                    for (auto &property : info->properties)
                    {
                        if (property.writable)
                        {
                            catalog["properties"][property.name] =
                                property.value_type ? str(property.value_type->name()) : "";
                        }
                        if (layout_target && property.name == attribute_name)
                        {
                            auto value = canvas_value(layout_target, property);
                            if (auto number = value ? value->try_get<const float>() : nullptr)
                            {
                                context["property"]["designerValue"] = *number;
                            }
                        }
                    }
                }
            }
        }
        if (prompt == "属性")
        {
            note("请先选择属性行");
            return;
        }
        if (prompt == "工具箱" && !toolbox->selection().empty())
        {
            auto type = toolbox->selection().front().key;
            context.erase("catalog");
            context.erase("id");
            context.erase("component");
            context.erase("parent");
            context.erase("properties");
            context.erase("events");
            context["type"] = type;
            context["name"] = "";
            prompt          = "工具箱中的 " + type + " 如何使用？请给出示例。";
        }
#ifdef STUDIO_NATIVE_ASSISTANT
        std::shared_ptr<UiSourceBuffer> document;
        if (active && !project && index.files[*active].page())
        {
            document = index.files[*active].session.document();
            if (source_selection && tabs.contains(*active))
            {
                auto selection = tabs.at(*active).editor->buffer().selection();
                auto first     = document->raw_offset(std::min(selection.anchor, selection.caret));
                auto last      = document->raw_offset(std::max(selection.anchor, selection.caret));
                if (first && last && *last > *first && *last - *first > 8192)
                {
                    note("源码选区超过 8192 字节，请缩小范围");
                    return;
                }
                if (first && last && *last > *first)
                {
                    context["selection"] = document->text().substr(*first, *last - *first);
                }
            }
        }
        native_assistant->open(context, std::move(document), std::move(prompt), send);
#else
        context["prompt"]        = prompt;
        // The project center has no project. Never inspect the process working directory.
        const auto &project_root = entry.empty() ? Workspace::state_dir() / "assistant-home" : root;
        auto        options      = project_command({"assistant", Path {project_root.native()}.path()});
        options.environment.emplace_back("STUDIO_ASSISTANT_CONTEXT", context.dump());
        str message = "Studio 助手    检查关联范围后发送问题";
        if (context.contains("property"))
        {
            message += "    " + context.at("type").get<str>() + " " + context.at("name").get<str>() + " · " +
                       context.at("property").at("name").get<str>();
        }
#ifdef STUDIO_ASSISTANT_BROWSER
        assistant_panel->open(std::move(options));
        note(std::move(message));
#else
        launch_assistant(std::move(options), std::move(message));
#endif
#endif
#endif
    }

    Workbench::~Workbench()
    {
        design_library_ui.reset();
        candidate_review.reset();
#ifdef STUDIO_NATIVE_ASSISTANT
        native_assistant.reset();
#elif defined(STUDIO_ASSISTANT_BROWSER)
        assistant_panel.reset();
#endif
        if (assistant_process)
        {
            assistant_process->close_stdin();
            (void)assistant_process->wait_until(SteadyClock::now() + std::chrono::seconds(2));
        }
        assistant_configuration.reset();
        console.timer.cancel();
        checkpoint.cancel();
        drag_scroll_timer.cancel();
    }

    void Workbench::launch_assistant(SubProcessOptions options, str message)
    {
        if (assistant_process)
        {
            auto exited = assistant_process->poll();
            if (exited && *exited)
            {
                assistant_process.reset();
            }
        }
        const bool own_assistant = !assistant_process;
        if (own_assistant)
        {
            options.stdin_mode = SubProcessStreamMode::Pipe;
            options.environment.emplace_back("STUDIO_AGENT_OWNER_PIPE", "1");
        }
        auto child = std::make_unique<SubProcess>();
        if (auto result = child->start(std::move(options)); !result)
        {
            note(result.error().message);
            return;
        }
        if (own_assistant)
        {
            assistant_process = std::move(child);
        }
        else
        {
            (void)child->detach_checked();
        }
        note(std::move(message));
    }

    void Workbench::project_center(str button)
    {
#ifdef STUDIO_PROJECT_TOOL
        for (auto &file : index.files)
        {
            if (file.session.document()->dirty())
            {
                note("请先保存草稿，再打开项目与源码工具");
                return;
            }
        }
        auto options = project_command(
            {"center", Path {root.native()}.path(), "--page",
             active && index.files[*active].page() ? index.files[*active].name : entry.string(), "--button", button});
        SubProcess child;
        if (auto result = child.start(std::move(options)); !result)
        {
            note(result.error().message);
            return;
        }
        take(child.detach_checked());
        note("项目与源码工具    应用更改后按 F5 重读");
#endif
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
                                                        {.mode       = SequencePublishMode::Fields,
                                                         .stable_key = [](const Any &, u64 row) -> Result<str>
                                                         {
                                                             return std::to_string(row);
                                                         }}));
        take(box.set_source(std::move(source)));
        take(box.set_selected_key({}));
        take(box.scroll_to(0));
    }

    void Workbench::outline_for(size_t id)
    {
        auto                             &file = index.files[id];
        auto                             &doc  = *file.session.document();
        auto                             &tab  = tabs.at(id);
        std::vector<str>                  rows;
        std::vector<TextPresentationSpan> styles;
        if (!file.page())
        {
            file.symbols.clear();
            if (file.name.ends_with(".py") || file.name.ends_with(".lua") || file.name.ends_with(".cpp") ||
                file.name.ends_with(".hpp") || file.name.ends_with(".h") || file.name.ends_with(".cc") ||
                file.name.ends_with(".c"))
            {
                Language language {file.name.ends_with(".lua"),
                                   !file.name.ends_with(".lua") && !file.name.ends_with(".py")};
                language.scan(doc.view(), dark);
                styles = std::move(language.spans);
                for (auto &[name, at] : language.members)
                {
                    file.symbols.push_back({
                        name,
                        {take(doc.raw_offset(at)), take(doc.raw_offset(at + name.size()))}
                    });
                }
                std::ranges::sort(file.symbols, {},
                                  [](auto &s)
                                  {
                                      return s.range.begin;
                                  });
            }
        }
        size_t line = 1, offset = 0;
        for (const auto &s : file.symbols)
        {
            auto begin = take(doc.view_offset(s.range.begin));
            line += std::count(doc.view().begin() + offset, doc.view().begin() + begin, '\n');
            offset          = begin;
            const auto icon = !s.problem.empty() ? "\ue613" : s.target ? "\ue615" : "\ue612";
            rows.push_back(std::format("{}  {}  {}", icon, line, s.title));
        }
        auto       symbol  = file.symbols.begin();
        const auto warning = dark ? Color {1, .54f, .46f, 1} : Color {.76f, .18f, .09f, 1};
        if (file.page())
        {
            for (const auto &token : doc.tokens())
            {
                if (styles.size() == 65536)
                {
                    break; // TextArea 的着色区间上限
                }
                const auto range = token.range;
                while (symbol != file.symbols.end() && symbol->range.end <= range.begin)
                {
                    ++symbol;
                }
                Color ink;
                if (symbol != file.symbols.end() && symbol->range.begin < range.end)
                {
                    ink = symbol->problem.empty() ? colors.info_text : warning;
                }
                else
                {
                    switch (token.kind)
                    {
                    case UiSourceTokenKind::Comment:
                        ink = dark ? Color {.54f, .68f, .57f, 1} : Color {.28f, .43f, .3f, 1};
                        break;
                    case UiSourceTokenKind::String:
                        ink = dark ? Color {.96f, .75f, .52f, 1} : Color {.64f, .26f, .09f, 1};
                        break;
                    case UiSourceTokenKind::Number:
                        ink = dark ? Color {.55f, .85f, .76f, 1} : Color {.02f, .43f, .38f, 1};
                        break;
                    case UiSourceTokenKind::Name:
                        {
                            auto name = std::string_view(doc.text()).substr(range.begin, range.end - range.begin);
                            constexpr std::string_view keywords[] {
                                "import", "component", "style", "on",   "true",    "false", "resource", "tr",   "if",
                                "else",   "repeat",    "as",    "slot", "present", "when",  "key",      "input"};
                            if (std::ranges::contains(keywords, name))
                            {
                                ink = dark ? Color {.8f, .66f, 1, 1} : Color {.49f, .19f, .69f, 1};
                            }
                            else if (std::string_view(doc.text()).substr(range.end).starts_with(':'))
                            {
                                ink = dark ? Color {.54f, .77f, 1, 1} : Color {.09f, .32f, .63f, 1};
                            }
                            else
                            {
                                continue;
                            }
                            break;
                        }
                    case UiSourceTokenKind::Incomplete:
                        ink = warning;
                        break;
                    case UiSourceTokenKind::Symbol:
                        continue;
                    }
                }
                styles.push_back({take(doc.view_offset(range.begin)), take(doc.view_offset(range.end)), ink});
            }
        }
        populate(*outline, std::move(rows));
        take(tab.editor->set_text_presentation(tab.editor->text_revision(), std::move(styles)));
        take(documents->changed(tab.key));
    }

    void Workbench::update_buttons()
    {
        auto *doc = active ? index.files[*active].session.document().get() : nullptr;
        for (auto button : {canvas_view, split_view, code_view})
        {
            take(button->set_enabled(doc && (button == code_view || index.files[*active].page())));
        }
        take(undo->set_enabled(doc && doc->can_undo()));
        take(redo->set_enabled(doc && doc->can_redo()));
        take(save->set_enabled(doc && !index.files[*active].image &&
                               (doc->dirty() || !index.files[*active].session.path())));
        take(close->set_enabled(active && !tabs.at(*active).pinned));
        take(caption->set_text(active ? (doc->dirty() ? "•  " : "") + index.files[*active].name : str {}));
        const bool image = active && index.files[*active].image;
        str        suffix;
        if (active)
        {
            const auto &name = index.files[*active].name;
            suffix           = name.substr(name.rfind('.') + 1);
            std::ranges::transform(suffix, suffix.begin(),
                                   [](unsigned char c)
                                   {
                                       return static_cast<char>(std::toupper(c));
                                   });
        }
        take(document_type->set_text(std::move(suffix)));
        take(document_mode->set_text(!active ? "" : image ? "只读" : "UTF-8"));
        take(caret_info->set_visibility(active && !image ? Visibility::Visible : Visibility::Collapsed));
        take(back->set_enabled(!history.empty()));
    }

    void Workbench::open(size_t id, std::optional<UiSourceRange> range, bool focus)
    {
        if (candidate_saving())
        {
            note("正在保存候选，请稍候");
            return;
        }
        auto      &file      = index.files[id];
        const bool switching = active != id;
        if (switching)
        {
            cancel_inline_text();
            cancel_drag();
            if (selection_path)
            {
                take(selection_path->set_path({}));
            }
        }
        const auto key =
            "doc-" + Crypto::hex_encode(
                         take(Crypto::sha256({reinterpret_cast<const u8 *>(file.name.data()), file.name.size()})));
        if (!file.page() && designing)
        {
            select_view(false, false);
        }
        if (!tabs.contains(id))
        {
            if (!file.page() && !file.image && file.reopen)
            {
                auto checked = StudioProfile::local(root, fs::u8path(file.name));
                if (!checked)
                {
                    note(checked.error().message);
                    return;
                }
                auto current = NativeDesigner::SourceFile::open(*checked);
                if (!current)
                {
                    note(current.error().message);
                    return;
                }
                file.session = std::move(*current);
                file.reopen  = false;
            }
            auto pane = std::make_unique<DockItem>();
            take(pane->set_key(key));
            take(pane->set_header("\ue614  " + file.name));
            take(pane->set_can_float(false));
            take(pane->set_can_auto_hide(false));
            auto *body = add<Container>(*pane, {.gap = 0, .flex = 1}, Flow::Grid);
            take(body->set_grid_columns({GridTrack::star()}));
            take(body->set_grid_rows({GridTrack::pixels(0), GridTrack::star()}));
            auto *design_slot = add<Border>(*body, {.row = 0});
            auto *source      = add<Container>(*body, {.gap = 0, .row = 1}, Flow::Grid);
            take(source->set_grid_columns({GridTrack::star()}));
            take(source->set_grid_rows({GridTrack::star()}));
            auto *editor = add<TextArea>(*source, {
                                                      .padding = {10, 8},
                                                      .row     = 0
            });
            editor->set_wrap(false);
            take(editor->set_automation_id("source:" + file.name));
            editor->set_retain_selection_on_blur(true);
            take(editor->set_accepts_return(true));
            take(editor->set_accepts_tab(true));
            take(editor->set_line_numbers(true));
            take(editor->set_document_source(file.session.document()));
            if (!file.session.path() && extraction && extraction->relative == file.name)
            {
                take(editor->set_read_only(true));
            }
            take(editor->set_style({.background = colors.canvas, .font_size = 15}));
            if (mono)
            {
                take(editor->set_text_font(mono));
            }
            Tab tab {editor, pane.get()};
            tab.body        = body;
            tab.design_slot = design_slot;
            tab.source      = source;
            if (file.image)
            {
                take(editor->set_visibility(Visibility::Collapsed));
                tab.image = add<ImageView>(*source, {.row = 0});
                take(tab.image->set_stretch(Stretch::Uniform));
                tab.loaded = take(tab.image->loaded.connect(
                    [this, id]
                    {
                        if (active == id)
                        {
                            note("图片预览    " + index.files[id].name);
                        }
                    }));
                tab.failed = take(tab.image->errors.connect(
                    [this, id](const Error &error)
                    {
                        if (active == id)
                        {
                            note("图片加载失败    " + error.message);
                        }
                    }));
                take(tab.image->set_source((Path {root.native()} / file.name).path()));
            }
            tab.edited = take(editor->changed.connect(
                [this, id](const str &)
                {
                    active                          = id;
                    index.files[id].editor_revision = index.files[id].session.document()->revision();
                    edited                          = true;
                    take(documents->changed(tabs.at(id).key));
                }));
            tab.key    = key;
            WorkbenchDocumentSource document_source;
            document_source.read = [this, id]() -> Result<WorkbenchDocumentState>
            {
                const auto &file = index.files[id];
                const auto &doc  = *file.session.document();
                return WorkbenchDocumentState {
                    doc.revision(), (doc.dirty() ? "•  " : "\ue614  ") + file.name, doc.dirty(),
                    !file.image && (!extraction || (id != extraction->owner && file.name != extraction->relative))};
            };
            document_source.save = [this, id](u64 revision) -> Result<std::optional<TaskHandle<void>>>
            {
                if (index.files[id].session.document()->revision() != revision)
                {
                    return std::unexpected(Error {ErrorKind::Stale, "studio.document", 0, "文档版本已变化"});
                }
                if (auto saved = save_document(id); !saved)
                {
                    return std::unexpected(saved.error());
                }
                return std::nullopt;
            };
            document_source.prepare_remove = [this, id]() -> Status
            {
                if (candidate_saving())
                {
                    return std::unexpected(Error {ErrorKind::Conflict, "studio.document", 0, "正在保存候选，请稍候"});
                }
                auto &tab = tabs.at(id);
                if (design_parent != tab.design_slot)
                {
                    return {};
                }
                closing_canvas = ClosingCanvas {id, index.files[id].session.document()->revision(),
                                                tab.editor->focused() ? tab.editor->id() : structure->id()};
                remember_canvas();
                cancel_drag();
                if (auto moved = design_parent->move_child(design_surface->id(), *design_storage); !moved)
                {
                    return moved;
                }
                design_parent = design_storage;
                return {};
            };
            document_source.navigate = [this, id](const WorkbenchSourceRequest &request) -> Status
            {
                auto *range = std::get_if<WorkbenchTextLocation>(&request.location);
                if (!range)
                {
                    return std::unexpected(
                        Error {ErrorKind::Unsupported, "studio.document", 0, "当前文档需要文本位置"});
                }
                auto &doc   = *index.files[id].session.document();
                auto  begin = doc.view_offset(range->begin), end = doc.view_offset(range->end);
                if (!begin)
                {
                    return std::unexpected(begin.error());
                }
                if (!end)
                {
                    return std::unexpected(end.error());
                }
                return tabs.at(id).editor->select({*begin, *end});
            };
            if (auto registered = documents->register_document(std::move(pane), std::move(document_source));
                !registered)
            {
                note(registered.error().message);
                return;
            }
            tabs.emplace(id, std::move(tab));
            mark_baseline(id);
        }
        auto &doc = *file.session.document();
        auto &tab = tabs.at(id);
        if (active != id || !tab.item->visible())
        {
            if (auto result = documents->activate(key); !result)
            {
                note(result.error().message);
                return;
            }
            if (designing && active != id)
            {
                remember_canvas();
                restore_canvas = true;
            }
            active = id;
            take(source_ask->attach_to(*tab.editor));
            std::erase(recent_files, file.name);
            recent_files.insert(recent_files.begin(), file.name);
            if (recent_files.size() > 20)
            {
                recent_files.resize(20);
            }
            caret.reset();
            select_project_file(file.name, true);
            outline_for(id);
        }
        if (file.page() && !restoring_workspace)
        {
            if (switching)
            {
                select_view(tab.view != Tab::View::Code, tab.view == Tab::View::Canvas && !range);
            }
            else if (range && focus && canvas_only)
            {
                select_view(true, false);
            }
        }
        if (focus && !file.image)
        {
            window.focus(canvas_only ? structure->id() : tab.editor->id());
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
        poll_candidate();
        refresh_layout_inspector();
        poll_artboards();
        poll_design_library();
        sync_candidate_documents();
        sync_project_files();
#ifdef STUDIO_NATIVE_ASSISTANT
        if (native_assistant)
        {
            native_assistant->update();
        }
#elif defined(STUDIO_ASSISTANT_BROWSER)
        assistant_panel->update();
#endif
        if (std::exchange(preview_retarget, false))
        {
            log_preview("retarget", {
                                        {"active", active ? index.files[*active].name : ""}
            });
            preview.reset();
            start_preview(false, true, true);
        }
        if (inline_edit && (!active || *active != inline_edit->file || !designing ||
                            index.files[inline_edit->file].session.document()->revision() != inline_edit->revision))
        {
            cancel_inline_text();
        }
        if (edited)
        {
            allow_exit = false;
            cancel_inline_text();
            take(selection_path->set_path({}));
            edited = false;
            sync_extraction();
            design_file.reset();
            schedule_checkpoint();
            caret.reset();
            preview_changed();
            index.relink_imports();
            index.rebuild();
            inspected.reset();
            refresh_files();
            outline_for(*active);
            update_buttons();
            const auto &file    = index.files[*active];
            const auto &doc     = *file.session.document();
            str         message = file.name + (doc.dirty() ? "    未保存" : "    与保存版本一致");
            if (file.page() && doc.error())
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
        if (assistant_restart_pending)
        {
            bool stopped = !assistant_process;
            if (assistant_process)
            {
                auto state = assistant_process->poll();
                stopped    = state && bool(*state);
                if (!stopped && SteadyClock::now() >= assistant_restart_deadline)
                {
                    note("助手尚未退出，请等待当前请求结束后重试");
                    assistant_restart_pending = false;
                }
            }
            if (stopped)
            {
                assistant_process.reset();
                assistant_restart_pending = false;
                ask_assistant();
            }
        }
        if (assistant_process && !assistant_restart_pending)
        {
            auto exited = assistant_process->poll();
            if (!exited || *exited)
            {
                if (!exited || !(*exited)->succeeded())
                {
                    note(exited ? std::format(
                                      "Studio 助手异常退出，请检查默认浏览器、Python 和 markdown-it-py    退出码 {}",
                                      (*exited)->exit_code)
                                : exited.error().message);
                }
                assistant_process.reset();
            }
        }
        for (auto &action : std::exchange(pending, {}))
        {
            action();
        }
        documents->update();
        advance_close_batch();
        sync_design_layout();
        // Transfer the results component outside docking callbacks, retaining its input state.
        for (auto *panel : {&test_results})
        {
            bool attach = panel->docked && !canvas_only;
            if (attach == panel->attached)
            {
                continue;
            }
            auto *from = attach ? panel->slot : panel->destination;
            auto *to   = attach ? panel->destination : panel->slot;
            if (auto result = from->move_child(panel->content->id(), *to); !result)
            {
                note(result.error().message);
                continue;
            }
            panel->attached = attach;
        }
        if (!closing && !exiting)
        {
            for (auto [item, button] : menu_buttons)
            {
                if (item->enabled() != button->enabled())
                {
                    take(item->set_enabled(button->enabled()));
                }
            }
            for (auto &[id, tab] : tabs)
            {
                if (tab.editor->focused() && id != active)
                {
                    open(id);
                    break;
                }
            }
            if (active && !index.files[*active].image)
            {
                auto &editor = *tabs.at(*active).editor;
                auto  offset = editor.buffer().selection().caret;
                if (offset != caret)
                {
                    caret     = offset;
                    auto text = std::string_view(editor.buffer().text()).substr(0, offset);
                    auto line = 1 + std::ranges::count(text, '\n');
                    text.remove_prefix(text.rfind('\n') + 1);
                    auto column = 1 + std::ranges::count_if(text,
                                                            [](unsigned char c)
                                                            {
                                                                return (c & 0xc0) != 0x80;
                                                            });
                    take(position->set_text(std::format("行 {}    列 {}", line, column)));
                }
            }
            if (designing)
            {
                sync_design();
            }
            if (inspecting && !designing)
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
        if (!file.page())
        {
            if (language_service("definition"))
            {
                return;
            }
            auto  &text  = doc.text();
            size_t start = caret, end = caret;
            auto   ident = [](unsigned char c)
            {
                return std::isalnum(c) || c == '_';
            };
            while (start && ident(text[start - 1]))
            {
                --start;
            }
            while (end < text.size() && ident(text[end]))
            {
                ++end;
            }
            auto target = std::ranges::find(file.symbols, text.substr(start, end - start), &Symbol::title);
            if (target == file.symbols.end())
            {
                note("当前文件未找到定义");
                return;
            }
            auto *editor = tabs.at(*active).editor;
            history.push_back({
                {*active, {}},
                doc.revision(),
                editor->buffer().selection(),
                editor->text_scroll()
            });
            open(*active, target->range, true);
            return;
        }
        auto found = std::ranges::find_if(file.symbols,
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

    void Workbench::quick_open(const str &kind)
    {
        if (window.has_text_composition())
        {
            return;
        }
        const bool files_only = kind == "QuickFile";
        const bool layouts    = kind == "QuickLayout";
        auto       names      = files_only ? project_documents() : std::vector<str> {};
        take(palette->set_source(
            [this, files_only, layouts, names]
            {
                std::vector<PaletteCommand> options;
                if (files_only)
                {
                    for (auto &name : names)
                    {
                        auto found = std::ranges::find(index.files, name, &File::name);
                        options.push_back({std::to_string(options.size()), name,
                                           tabs.contains(found - index.files.begin())  ? "已打开"
                                           : std::ranges::contains(recent_files, name) ? "最近文件"
                                                                                       : "项目文件"});
                    }
                }
                else
                {
                    for (const auto &action : actions)
                    {
                        auto option = action.option;
                        if (layouts && !option.id.starts_with("layout."))
                        {
                            continue;
                        }
                        option.enabled = action.button ? action.button->enabled()
                                                       : !option.id.starts_with("layout.") || active.has_value();
                        if (option.id.starts_with("layout.应用") || option.id.starts_with("layout.删除"))
                        {
                            option.enabled =
                                option.enabled && presets.contains(option.label.substr(str("应用").size()));
                        }
                        options.push_back(std::move(option));
                    }
                }
                return options;
            },
            [this, files_only, names](const str &id) -> Status
            {
                if (files_only)
                {
                    pending.push_back(
                        [this, name = names.at(std::stoull(id))]
                        {
                            open_local(name);
                        });
                }
                else
                {
                    for (const auto &action : actions)
                    {
                        if (action.option.id == id)
                        {
                            pending.push_back(action.run);
                            break;
                        }
                    }
                }
                return {};
            }));
        str title = files_only ? "快速打开" : layouts ? "工作台布局" : "命令面板";
        take(palette_title->set_text(title + "    ·    输入筛选，Enter 确认"));
        take(palette->set_query(""));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note(title);
    }

    void Workbench::suggest()
    {
        if (!active || !index.files[*active].session.path() || window.has_text_composition())
        {
            return;
        }
        auto id = *active;
        if (language_service("completion"))
        {
            return;
        }
        auto options = index.files[id].page() ? complete(index, id, tabs.at(id).editor->buffer().selection())
                                              : Completion {index.files[id].session.document()->revision()};
        if (!index.files[id].page())
        {
            options.candidates.clear();
            auto &view  = index.files[id].session.document()->view();
            auto  at    = tabs.at(id).editor->buffer().selection().caret;
            auto  begin = at;
            while (begin && (std::isalnum(static_cast<unsigned char>(view[begin - 1])) || view[begin - 1] == '_'))
            {
                --begin;
            }
            options.range = {begin, at};
            for (auto &symbol : index.files[id].symbols)
            {
                if (symbol.title.starts_with(view.substr(begin, at - begin)))
                {
                    options.candidates.emplace(symbol.title, "文档符号");
                }
            }
        }
        show_completion(id, std::move(options));
    }

    void Workbench::show_completion(size_t id, Completion options)
    {
        if (options.candidates.empty())
        {
            note("当前位置没有补全候选");
            return;
        }
        std::vector<PaletteCommand> commands;
        for (auto &[name, kind] : options.candidates)
        {
            commands.push_back({name, name, kind});
        }
        std::ranges::stable_partition(commands,
                                      [](const PaletteCommand &option)
                                      {
                                          return option.description.ends_with(" 属性");
                                      });
        const auto &view = index.files[id].session.document()->view();
        take(palette->set_source(
            [commands = std::move(commands)]
            {
                return commands;
            },
            [this, id, revision = options.revision, range = options.range,
             expected =
                 view.substr(options.range.begin, options.range.end - options.range.begin)](const str &name) -> Status
            {
                if (active != id)
                {
                    return std::unexpected(Error {ErrorKind::Conflict, "studio.complete", 0, "请重新选择文档"});
                }
                auto &doc    = *index.files[id].session.document();
                auto  result = doc.replace_view(revision, range, expected, name);
                if (!result)
                {
                    return result;
                }
                edited = true;
                window.invalidate_close_approval();
                return tabs.at(id).editor->synchronize_document();
            }));
        take(palette_title->set_text("源码补全    ·    输入筛选，Enter 插入"));
        take(palette->set_query(""));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note("源码补全    " + palette->current_key());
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
        if (candidate_saving())
        {
            note("正在保存候选，请稍候");
            return;
        }
        if (!active)
        {
            return;
        }
        if (save_extraction())
        {
            return;
        }
        if (auto saved = save_document(*active); !saved)
        {
            note(saved.error().message);
        }
    }

    Status Workbench::save_document(size_t id)
    {
        auto &file = index.files[id];
        if (!file.session.document()->dirty())
        {
            return {};
        }
        if (tabs.at(id).editor->buffer().preedit())
        {
            return std::unexpected(Error {ErrorKind::ConfirmationRequired, "studio.document", 0, "请先完成输入法组合"});
        }
        if (file.page() && file.session.document()->error())
        {
            return std::unexpected(
                Error {ErrorKind::Parse, "studio.document", 0, file.name + "    请先修复语法错误，再保存。草稿仍在。"});
        }
        if (file.session.path() ? !StudioProfile::local(root, fs::u8path(file.name))
                                : fs::weakly_canonical(root / fs::u8path(file.name)) != root / fs::u8path(file.name))
        {
            return std::unexpected(
                Error {ErrorKind::Stale, "studio.document", 0, file.name + "    文件路径已变化，未保存"});
        }
        const auto saved = !file.session.path() ? file.session.save(Path {(root / fs::u8path(file.name)).native()})
                                                : file.session.save_current();
        if (saved.published())
        {
            mark_baseline(id);
            take(documents->changed(tabs.at(id).key));
            update_buttons();
            note(file.name + (saved.succeeded() ? "    已保存" : "    已写入，但未确认持久化"));
            schedule_checkpoint(true);
        }
        else
        {
            auto error    = saved.error.value_or(Error {ErrorKind::Io, "studio.document", 0, "保存未发布"});
            error.message = file.name + "    " +
                            (error.kind == ErrorKind::ExternalModification ? "检测到外部修改，未覆盖。草稿仍在。"
                                                                           : "未保存，草稿仍在。" + error.message);
            return std::unexpected(std::move(error));
        }
        if (!saved.succeeded())
        {
            auto error =
                saved.error.value_or(Error {ErrorKind::DurabilityUncertain, "studio.document", 0, "未确认持久化"});
            error.message = file.name + "    已写入，但未确认持久化";
            return std::unexpected(std::move(error));
        }
        return {};
    }

    void Workbench::ask(std::optional<size_t> tab)
    {
        if (candidate_saving())
        {
            note("正在保存候选，请稍候");
            return;
        }
        closing    = tab;
        exiting    = !tab;
        auto count = std::ranges::count_if(index.files,
                                           [](const File &f)
                                           {
                                               return f.session.document()->dirty();
                                           });
        take(question->set_text(
            tab ? index.files[*tab].name + " 有未保存的修改，放弃并关闭？"
                : std::format("有 {} 份未保存的文档，放弃全部修改并{}？", count, start_page ? "关闭项目" : "退出")));
        take(caption->set_visibility(Visibility::Collapsed));
        take(bar->set_visibility(Visibility::Collapsed));
        take(body->set_enabled(false));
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
        take(caption->set_visibility(Visibility::Visible));
        take(body->set_enabled(true));
        if (discard_changes && quit)
        {
            allow_exit = true;
            app.request_close();
            return;
        }
        start_page.reset();
        if (discard_changes && id)
        {
            auto prompt = std::exchange(document_prompt, {});
            if (prompt)
            {
                take(documents->resolve_close(*prompt, WorkbenchCloseDecision::Discard));
            }
        }
        else
        {
            auto prompt = std::exchange(document_prompt, {});
            if (prompt)
            {
                take(documents->resolve_close(*prompt, WorkbenchCloseDecision::Cancel));
            }
            if (active)
            {
                window.focus(tabs.at(*active).editor->id());
            }
            note("已取消关闭，保留所有草稿");
        }
    }

    void Workbench::remove(size_t id)
    {
        if (candidate_saving())
        {
            note("正在保存候选，请稍候");
            return;
        }
        if (!tabs.contains(id) || tabs.at(id).pinned)
        {
            return;
        }
        if (auto requested = documents->request_close(tabs.at(id).key); !requested)
        {
            note(requested.error().message);
        }
    }

    void Workbench::removed(size_t id, bool discard_changes)
    {
        auto &file = index.files[id];
        tabs.erase(id);
        inspected.reset();
        std::erase_if(history,
                      [id](const auto &step)
                      {
                          return step.source.file == id;
                      });
        file.session.document()->discard_changes();
        if (!file.session.path() && (!extraction || extraction->relative != file.name))
        {
            file.draft_absent = true;
        }
        file.reopen = true;
        if (discard_changes)
        {
            sync_extraction();
        }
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
            if (designing)
            {
                select_view(false, false);
            }
            if (inspecting)
            {
                toggle_panel("properties");
            }
            take(position->set_text(""));
            project_selection.reset();
            take(files->set_selected_node({}));
            populate(*outline, {});
            note("从左侧打开文件");
        }
        update_buttons();
        pending.push_back(
            [this]
            {
                sync_extraction();
            });
        if (discard_changes)
        {
            schedule_checkpoint(true);
        }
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
            auto location = StudioSource::locate_import(root, live, node, (root / entry).lexically_normal());
            if (!location)
            {
                return message(location.error().message);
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
            name  = project_path(fs::u8path(Path {node.source.file}.path()).lexically_relative(root));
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
        if (std::ranges::any_of(index.files,
                                [](const File &f)
                                {
                                    return f.present() && !f.image &&
                                           (f.session.document()->dirty() || (f.page() && !f.session.path()));
                                }))
        {
            note("项目仍有未保存草稿，请先保存或明确放弃，再刷新项目");
            return;
        }
        if (candidate_saving())
        {
            note("正在保存候选，请稍候");
            return;
        }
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
        std::vector<size_t> ids;
        for (auto &[id, tab] : tabs)
        {
            tab.pinned = false;
            take(tab.item->set_can_close(true));
            ids.push_back(id);
        }
        auto replacement = std::make_shared<Index>(std::move(*next));
        close_documents(std::move(ids),
                        [this, replacement]
                        {
                            if (!tabs.empty())
                            {
                                note("文档未能全部关闭，保留原项目");
                                return;
                            }
                            if (preview)
                            {
                                stop_preview("项目已重读，按 F7 重新预览");
                            }
                            if (run_session)
                            {
                                stop_run();
                            }
                            design_file.reset();
                            extraction.reset();
                            index = std::move(*replacement);
                            history.clear();
                            refresh_files();
                            open(0);
                        });
    }
} // namespace StudioProject
