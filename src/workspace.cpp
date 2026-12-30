#include "workbench.hpp"
#include "artboards.hpp"
#include "profile.hpp"
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <nlohmann/json.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <fstream>
#include <iostream>

namespace StudioProject
{
    using namespace StudioUi;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;

    static str digest(const str &text)
    {
        return Crypto::hex_encode(take(Crypto::sha256({reinterpret_cast<const u8 *>(text.data()), text.size()})));
    }

    static fs::path recovery_file(fs::path file)
    {
        return file += ".recovery";
    }

    static Status publish_json(const fs::path &file, const Json &data, bool replace = true)
    {
        auto writer = AtomicFileWriter::create(Path {file.native()}, {.replace_existing = replace});
        if (!writer)
        {
            return std::unexpected(writer.error());
        }
        auto text = data.dump(2) + "\n";
        if (auto result = writer->write({reinterpret_cast<const u8 *>(text.data()), text.size()}); !result)
        {
            return result;
        }
        auto outcome = writer->commit();
        if (!outcome.succeeded())
        {
            return std::unexpected(*outcome.error);
        }
        return {};
    }

    fs::path Workspace::state_dir()
    {
        if (auto base = std::getenv("XDG_STATE_HOME"); base && *base)
        {
            return fs::path(base) / "simple-studio";
        }
#ifdef _WIN32
        auto home = std::getenv("USERPROFILE");
#else
        auto home = std::getenv("HOME");
#endif
        return (home ? fs::path(home) : fs::temp_directory_path()) / ".local/state/simple-studio";
    }

    void Workspace::load()
    {
        const auto data = Json::parse(std::ifstream(file));
        if (data.at("format") != "simple-studio.workspace")
        {
            throw std::runtime_error("无法识别工作区文件");
        }
        if (data.value("version", 1) < 1 || data.value("version", 1) > 2)
        {
            throw std::runtime_error("无法识别工作区版本");
        }
        auto path = [&](const char *key)
        {
            auto utf8 = data.at(key).get<str>();
            return fs::path(std::u8string(utf8.begin(), utf8.end())).string();
        };
        project                   = path("project");
        entry                     = path("entry");
        host                      = path("host");
        candidate                 = path("candidate");
        light                     = data.at("light").get<bool>();
        active                    = data.at("active").get<str>();
        results_open              = data.value("results_open", false);
        console_open              = data.value("console", false);
        recent                    = data.value("recent", std::vector<str>());
        documents                 = data.at("documents").get<std::vector<str>>();
        layout                    = take(parse_dock_workspace(data.at("layout").dump()));
        grouped                   = data.value("group_properties", true);
        filtering                 = data.value("show_property_search", false);
        artboards                 = data.value("artboards", Json::array());
        favorites                 = data.value("favorites", std::set<str> {});
        favorite_properties       = data.value("favorite_properties", std::set<str> {});
        property_table.collapsed  = data.value("collapsed_properties", std::set<str> {});
        property_table.name_ratio = data.value("property_name_ratio", property_table.name_ratio);
        pinned                    = data.value("pinned", std::set<str> {});
        if (data.contains("presets"))
        {
            for (auto &[name, item] : data.at("presets").items())
            {
                presets[name] = {take(parse_dock_workspace(item.at("layout").dump())), item.at("design").get<bool>(),
                                 item.at("full").get<bool>()};
            }
        }
        if (data.contains("views"))
        {
            for (auto &[name, state] : data.at("views").items())
            {
                const auto mode = state.value("mode", str("canvas"));
                if (mode != "canvas" && mode != "split" && mode != "code")
                {
                    throw std::runtime_error("无法识别文档视图：" + name);
                }
                views[name] = {
                    state.at("digest").get<str>(),
                    state.value("mode", str("canvas")),
                    {state.at("anchor").get<size_t>(), state.at("caret").get<size_t>()},
                    {state.at("x").get<float>(), state.at("y").get<float>()},
                    state.value("folded", std::set<str> {}
                     ),
                    state.value("canvas_locked", std::set<str> {}
                     ),
                    state.value("canvas_hidden", std::set<str> {}
                     ),
                    {state.value("canvas_x", 0.f), state.value("canvas_y", 0.f)},
                    std::clamp(state.value("canvas_zoom", 1.f), .25f, 8.f)
                };
            }
        }
    }

    void Workbench::mark_baseline(size_t id)
    {
        tabs.at(id).baseline = digest(index.files[id].session.document()->text());
    }

    void Workbench::restore_workspace_views(std::vector<str> &notes)
    {
        const auto      path = recovery_file(settings.file);
        std::error_code ec;
        recovery_pending = fs::exists(path, ec);
        recovery_blocked = bool(ec);
        if (recovery_pending)
        {
            // Only restore a batch whose entire disk baseline still matches. Never publish source here.
            recovery_blocked = true;
            try
            {
                auto data = Json::parse(std::ifstream(path));
                if (data.at("format") != "simple-studio.recovery" ||
                    data.at("project") != Path {root.native()}.path() ||
                    data.at("entry") != Path {entry.native()}.path() || !data.at("drafts").is_object())
                {
                    throw std::runtime_error("恢复文件与当前项目不匹配");
                }
                auto                                  restored            = index;
                auto                                  restored_extraction = extraction;
                std::map<size_t, UiSourceReplacement> changes;
                std::vector<File>                     additions;
                for (auto &[name, item] : data.at("drafts").items())
                {
                    const auto relative = fs::u8path(name);
                    if (relative.empty() || relative.has_root_path() || relative != relative.lexically_normal() ||
                        name.contains('\\') || name.contains('\0') || *relative.begin() == "..")
                    {
                        throw std::runtime_error("恢复路径无效");
                    }
                    const bool created = item.value("created", false);
                    auto       file    = std::ranges::find(restored.files, name, &File::name);
                    bool       added   = false;
                    if (created)
                    {
                        if (relative.extension() != ".gui" || fs::exists(root / relative) ||
                            file != restored.files.end())
                        {
                            throw std::runtime_error("新建恢复目标已存在 " + name);
                        }
                        auto empty = take(UiSourceBuffer::create("", name));
                        additions.push_back({name, NativeDesigner::SourceFile(std::move(empty))});
                        file  = additions.end() - 1;
                        added = true;
                    }
                    else if (file == restored.files.end())
                    {
                        auto path = take(StudioProfile::local(root, relative));
                        additions.push_back({name, take(NativeDesigner::SourceFile::open(path))});
                        file  = additions.end() - 1;
                        added = true;
                    }
                    if (!added)
                    {
                        file->session =
                            take(NativeDesigner::SourceFile::open(take(StudioProfile::local(root, relative))));
                    }
                    const size_t id =
                        added ? restored.files.size() + additions.size() - 1 : size_t(file - restored.files.begin());
                    const auto &text = file->session.document()->text();
                    if (!created && item.at("base") != digest(text))
                    {
                        throw std::runtime_error("磁盘已变化 " + name);
                    }
                    auto draft = item.at("text").get<str>();
                    if (!UiSourceBuffer::create(draft))
                    {
                        throw std::runtime_error("无法恢复 " + name);
                    }
                    file->draft_base = created ? str {} : item.at("base").get<str>();
                    changes[id]      = {
                        {0, text.size()},
                        text,
                        std::move(draft)
                    };
                }
                if (data.contains("extraction"))
                {
                    const auto &item       = data.at("extraction");
                    const auto  owner      = item.at("owner").get<str>();
                    const auto  name       = item.at("name").get<str>();
                    const auto  definition = item.at("definition").get<str>();
                    auto        file       = std::ranges::find(restored.files, owner, &File::name);
                    auto        id         = size_t(file - restored.files.begin());
                    auto        parsed     = UiDocument::parse(definition);
                    auto        path       = owner.substr(0, owner.rfind('/') + 1) + name + ".gui";
                    if (!changes.contains(id) || std::ranges::count_if(restored.files, &File::page) >= 65 || !parsed ||
                        parsed->source_snapshot()->components.size() != 1 ||
                        parsed->source_snapshot()->components.front().name != name ||
                        !parsed->source_snapshot()->imports.empty() || name.empty() || name.size() > 80 ||
                        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") !=
                            str::npos ||
                        std::ranges::find(restored.files, path, &File::name) != restored.files.end())
                    {
                        throw std::runtime_error("无法恢复提取的组件");
                    }
                    restored_extraction =
                        Extraction {.owner = id, .name = name, .relative = path, .definition = definition};
                }
                restored.files.reserve(restored.files.size() + additions.size());
                for (auto &file : additions)
                {
                    restored.files.push_back(std::move(file));
                }
                std::vector<UiSourceBatchEdit> edits;
                for (const auto &[id, edit] : changes)
                {
                    const auto &doc = restored.files[id].session.document();
                    edits.push_back({doc, doc->revision(), {edit}});
                }
                if (!edits.empty())
                {
                    auto recovered_group = take(UiSourceBuffer::apply_group(edits));
                    if (recovered_group)
                    {
                        recovered_group->set_history_guard(
                            [this, life = std::weak_ptr(assistant_life)]() -> Status
                            {
                                if (life.expired() || candidate_saving() || window.has_text_composition())
                                {
                                    return std::unexpected(
                                        Error {ErrorKind::Conflict, "studio.recovery", 0, "请先完成输入法组合或保存"});
                                }
                                return {};
                            });
                        for (const auto &[id, edit] : changes)
                        {
                            if (!restored.files[id].session.path())
                            {
                                restored.files[id].created_by = recovered_group;
                            }
                        }
                    }
                }
                // Recovered imports may refer to a disk component unreachable from the old saved entry.
                for (size_t cursor = 0; cursor < restored.files.size(); ++cursor)
                {
                    const auto name   = restored.files[cursor].name;
                    const auto source = restored.files[cursor].session.document()->snapshot();
                    if (!source)
                    {
                        continue;
                    }
                    for (const auto &import : source->imports)
                    {
                        const auto relative =
                            (fs::u8path(name).parent_path() / fs::u8path(import.path)).lexically_normal();
                        const auto key = relative.generic_string();
                        if (std::ranges::find(restored.files, key, &File::name) != restored.files.end())
                        {
                            continue;
                        }
                        if (restored.files.size() >= 65)
                        {
                            throw std::runtime_error("恢复导入文件超过65份");
                        }
                        auto path = StudioProfile::local(root, relative);
                        if (!path)
                        {
                            continue; // Preserve incomplete user imports as index diagnostics.
                        }
                        auto file = NativeDesigner::SourceFile::open(*path);
                        if (file)
                        {
                            restored.files.push_back({key, std::move(*file)});
                        }
                    }
                }
                index      = std::move(restored);
                extraction = std::move(restored_extraction);
                for (const auto &[id, edit] : changes)
                {
                    if (!tabs.contains(id))
                    {
                        continue;
                    }
                    auto &doc = *index.files[id].session.document();
                    auto &tab = tabs.at(id);
                    take(tab.editor->set_document_source(index.files[id].session.document()));
                    take(tab.item->set_header((doc.dirty() ? "•  " : "\ue614  ") + index.files[id].name));
                }
                if (!additions.empty())
                {
                    notes.push_back("已恢复新文件／未打开草稿；上一会话整组历史未恢复");
                }
                sync_extraction();
                index.relink_imports();
                index.rebuild();
                refresh_files();
                if (active)
                {
                    outline_for(*active);
                }
                update_buttons();
                recovery_blocked = false;
            }
            catch (const std::exception &error)
            {
                std::cerr << error.what() << '\n';
            }
        }
        for (auto &[id, tab] : tabs)
        {
            auto &file = index.files[id];
            auto  view = settings.views.find(file.name);
            if (view != settings.views.end())
            {
                tab.view = view->second.mode == "code"    ? Tab::View::Code
                           : view->second.mode == "split" ? Tab::View::Split
                                                          : Tab::View::Canvas;
                if (view->second.digest != digest(file.session.document()->text()))
                {
                    notes.push_back(file.name + "：文档已变更，仅恢复视图");
                    continue;
                }
            }
            if (view != settings.views.end())
            {
                tab.folded        = view->second.folded;
                tab.canvas_locked = view->second.canvas_locked;
                tab.canvas_hidden = view->second.canvas_hidden;
                tab.canvas_scroll = view->second.canvas_scroll;
                tab.canvas_zoom   = view->second.canvas_zoom;
                if (tab.editor->select(view->second.selection))
                {
                    tab.editor->set_text_scroll(view->second.scroll);
                }
            }
        }
        if (active && index.files[*active].page())
        {
            const auto mode = tabs.at(*active).view;
            select_view(mode != Tab::View::Code, mode == Tab::View::Canvas);
            if (settings.layout)
            {
                const auto restored = workspace->restore_available(*settings.layout);
                if (!restored)
                {
                    notes.push_back("布局恢复失败：" + restored.error().message);
                }
                sync_panels();
                // Restored central selection must agree with the authoritative active document.
                if (auto selected = dock->select(tabs.at(*active).item->key()); !selected)
                {
                    notes.push_back("文档页签恢复失败：" + selected.error().message);
                }
            }
        }
        if (recovery_pending || recovery_blocked)
        {
            if (inspecting)
            {
                sync_properties(true);
            }
            notes.push_back(recovery_blocked ? "草稿恢复冲突，请核对工作区旁的 .recovery 文件，已暂停自动备份"
                                             : "已恢复未保存草稿，保存前请核对");
        }
    }

    void Workbench::schedule_checkpoint(bool immediate)
    {
        if (settings.file.empty() || recovery_blocked)
        {
            return;
        }
        if (immediate)
        {
            checkpoint.cancel();
            checkpoint = {};
            save_workspace(true);
            return;
        }
        // Keep the first deadline even during continuous typing.
        if (checkpoint.valid())
        {
            return;
        }
        auto &runtime = app.runtime();
        auto  timer   = runtime.scheduler()->schedule_after(std::chrono::milliseconds(400), runtime.main_executor(),
                                                            [this]
                                                            {
                                                             checkpoint = {};
                                                             save_workspace(true);
                                                            });
        if (timer)
        {
            checkpoint = std::move(*timer);
        }
        else
        {
            note("无法安排草稿备份");
        }
    }

    void Workbench::save_workspace(bool checkpoint_drafts)
    {
        auto state = workspace->snapshot();
        if (!state)
        {
            std::cerr << state.error().describe() << '\n';
            return;
        }
        auto layout = serialize_dock_workspace(*state);
        if (!layout)
        {
            std::cerr << layout.error().describe() << '\n';
            return;
        }
        Json views = Json::object(), drafts = Json::object();
        Json layouts = Json::object();
        for (auto &[name, preset] : presets)
        {
            layouts[name] = {
                {"layout", Json::parse(take(serialize_dock_workspace(preset.dock)))},
                {"design", preset.design                                           },
                {"full",   preset.full                                             }
            };
        }
        remember_canvas();
        std::vector<str> opened, pinned;
        for (auto &[id, tab] : tabs)
        {
            auto &file = index.files[id];
            auto &doc  = *file.session.document();
            if (!file.present())
            {
                continue;
            }
            opened.push_back(file.name);
            if (tab.pinned)
            {
                pinned.push_back(file.name);
            }
            const auto selection = tab.editor->buffer().selection();
            const auto scroll    = tab.editor->text_scroll();
            views[file.name]     = {
                {"digest", doc.dirty() ? digest(doc.text()) : tab.baseline                },
                {"anchor", selection.anchor                                               },
                {"caret",  selection.caret                                                },
                {"x",      scroll.x                                                       },
                {"y",      scroll.y                                                       },
                {"mode",   tab.view == Tab::View::Code    ? "code"
                         : tab.view == Tab::View::Split ? "split"
                                                        : "canvas"},
                {"folded", tab.folded                                                     }
            };
            if (file.page())
            {
                auto &view            = views[file.name];
                view["canvas_locked"] = tab.canvas_locked;
                view["canvas_hidden"] = tab.canvas_hidden;
                view["canvas_x"]      = tab.canvas_scroll.x;
                view["canvas_y"]      = tab.canvas_scroll.y;
                view["canvas_zoom"]   = tab.canvas_zoom;
            }
            if (checkpoint_drafts && doc.dirty())
            {
                drafts[file.name] = {
                    {"base", tab.baseline},
                    {"text", doc.text()  }
                };
            }
        }
        if (checkpoint_drafts)
        {
            for (const auto &file : index.files)
            {
                const auto &doc = *file.session.document();
                if (!file.present() || file.image || (!doc.dirty() && file.session.path()))
                {
                    continue;
                }
                const bool created = file.created_by || !file.session.path();
                if (created && !file.session.path())
                {
                    drafts[file.name] = {
                        {"created", true      },
                        {"text",    doc.text()}
                    };
                }
                else if (!drafts.contains(file.name) && !file.draft_base.empty())
                {
                    drafts[file.name] = {
                        {"base", file.draft_base},
                        {"text", doc.text()     }
                    };
                }
            }
        }
        const Json artboard_settings = artboards ? Json(artboards->specs) : settings.artboards;
        const auto table = properties->table_state();
        Json       data              = {
            {"artboards",            artboard_settings                                                 },
            {"version",              2                                                                 },
            {"format",               "simple-studio.workspace"                                         },
            {"project",              Path {root.native()}.path()                                       },
            {"entry",                Path {entry.native()}.path()                                      },
            {"light",                !dark                                                             },
            {"host",                 settings.host.empty() ? str {} : preview_host.path()              },
            {"candidate",            run_session ? Path {run_session->profile.native()}.path() : str {}},
            {"active",               active ? index.files[*active].name : str {}                       },
            {"group_properties",     grouped                                                           },
            {"show_property_search", filtering                                                         },
            {"favorite_properties",  favorite_properties                                               },
            {"collapsed_properties", table.collapsed                                                   },
            {"property_name_ratio",  table.name_ratio                                                  },
            {"favorites",            favorites                                                         },
            {"presets",              layouts                                                           },
            {"pinned",               pinned                                                            },
            {"views",                views                                                             },
            {"results_open",         test_results.docked                                               },
            {"console",              console.output && !state->hidden.contains("console")              },
            {"recent",               recent_files                                                      },
            {"documents",            opened                                                            },
            {"layout",               Json::parse(*layout)                                              }
        };
        if (auto result = publish_json(settings.file, data); !result)
        {
            note("工作区保存失败    " + result.error().message);
            std::cerr << result.error().describe() << '\n';
            return;
        }
        if (!checkpoint_drafts)
        {
            std::error_code ec;
            auto            base = Workspace::state_dir();
            fs::create_directories(base, ec);
            if (!ec)
            {
                (void)publish_json(base / "last.json", Path {settings.file.native()}.path());
            }
        }
        if (recovery_blocked)
        {
            return;
        }
        auto path = recovery_file(settings.file);
        if (!drafts.empty())
        {
            Json recovery = {
                {"format",  "simple-studio.recovery"},
                {"project", data["project"]         },
                {"entry",   data["entry"]           },
                {"drafts",  std::move(drafts)       }
            };
            if (extraction && index.files.back().page() && !index.files.back().session.path())
            {
                recovery["extraction"] = {
                    {"owner",      index.files[extraction->owner].name},
                    {"name",       extraction->name                   },
                    {"definition", extraction->definition             }
                };
            }
            if (auto result = publish_json(path, recovery, recovery_pending); !result)
            {
                note("草稿备份失败    " + result.error().message);
                return;
            }
            recovery_pending = true;
        }
        else if (recovery_pending)
        {
            std::error_code ec;
            fs::remove(path, ec);
            recovery_pending = bool(ec);
            if (ec)
            {
                note("无法清理草稿备份    " + ec.message());
            }
        }
    }
} // namespace StudioProject
