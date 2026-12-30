#include "workbench.hpp"
#include "design_library.hpp"
#include "profile.hpp"
#include <libsimple/core/fs/runtime_directory.hpp>
#include <libsimple/core/utils/uuid.hpp>

namespace StudioProject
{
    using namespace StudioUi;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;

    void Workbench::show_design_library()
    {
        if (!active || !index.files[*active].page() || window.has_text_composition())
        {
            note("请先打开 GUI 页面并完成输入");
            return;
        }
        if (!designing)
        {
            toggle_design();
        }
        if (!current_design())
        {
            note("等待设计文档就绪");
            return;
        }
        // Load project declarations without opening editor tabs. Existing draft buffers remain authoritative.
        for (const auto &name : project_documents())
        {
            if (!name.ends_with(".gui") || std::ranges::any_of(index.files,
                                                               [&](const auto &f)
                                                               {
                                                                   return f.name == name;
                                                               }))
            {
                continue;
            }
            if (std::ranges::count_if(index.files, &File::page) >= 65)
            {
                break;
            }
            auto imported = read(root, fs::u8path(name));
            if (!imported)
            {
                continue;
            }
            for (auto &file : imported->files)
            {
                if (std::ranges::none_of(index.files,
                                         [&](const auto &f)
                                         {
                                             return f.name == file.name;
                                         }))
                {
                    index.files.push_back(std::move(file));
                }
            }
        }
        index.relink_imports();
        index.rebuild();
        projection = std::make_unique<DesignSnapshot>();
        if (auto staged = projection->stage(index); !staged)
        {
            note(staged.error().message);
            return;
        }
        if (!design_library_ui)
        {
            design_library_ui = std::make_unique<DesignLibrary>();
            auto &ui          = *design_library_ui;
            ui.dialog         = add<FormFlyout>(*body, {});
            take(ui.dialog->set_title("组件与设计系统"));
            take(ui.dialog->set_automation_id("DesignLibrary"));
            take(ui.dialog->set_apply_text("关闭"));
            take(ui.dialog->set_cancel_text("返回设计"));
            take(ui.dialog->set_options(
                {.mode = OverlayMode::Popup, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            take(ui.dialog->set_layout({.width = 1000, .max_height = 760, .padding = 16}));
            take(ui.dialog->set_style({.foreground = colors.text,
                                       .background = colors.surface,
                                       .border     = colors.border,
                                       .accent     = colors.accent,
                                       .font_size  = 14}));
            ui.search = add<TextBox>(ui.dialog->body(), {
                                                            .height  = 36,
                                                            .padding = {10, 6}
            });
            take(ui.search->set_automation_id("LibrarySearch"));
            ui.search->set_semantic_name("搜索组件、样式和令牌");
            take(links.add(ui.search->changed.connect(
                [this](const str &)
                {
                    pending.push_back(
                        [this]
                        {
                            filter_design_library();
                        });
                })));
            take(ui.dialog->body().set_vertical_scrollbar(ScrollBarVisibility::Visible));
            auto *tools = add<Container>(ui.dialog->body(), {.gap = 8}, Flow::Wrap);
            ui.columns  = add<Container>(ui.dialog->body(), {.height = 360, .gap = 12}, Flow::Grid);
            take(ui.columns->set_grid_columns({GridTrack::pixels(280), GridTrack::star()}));
            ui.entries = add<ListBox>(*ui.columns, {.height = 360, .column = 0});
            take(ui.entries->set_text_field(1));
            take(ui.entries->set_automation_id("LibraryEntries"));
            take(links.add(ui.entries->selection_changed.connect(
                [this](const auto &)
                {
                    pending.push_back(
                        [this]
                        {
                            auto &u = *design_library_ui;
                            if (!u.entries->selected_key().empty())
                            {
                                select_design_library(std::stoull(u.entries->selected_key()));
                            }
                        });
                })));
            auto *right = add<Container>(*ui.columns, {.height = 360, .gap = 8, .column = 1}, Flow::Scroll);
            take(right->set_vertical_scrollbar(ScrollBarVisibility::Visible));
            ui.details = label(*right, "", colors.text, 14);
            ui.details->set_wrap(true);
            take(ui.details->set_automation_id("LibraryDetails"));
            auto *hint = label(*right, "组件参数使用 JSON 对象，值为 GUI 表达式字符串；令牌编辑使用一个 JSON 值。",
                               colors.secondary_text, 12);
            hint->set_wrap(true);
            ui.parameters = add<TextArea>(*right, {
                                                      .height  = 90,
                                                      .padding = {10, 8}
            });
            take(ui.parameters->set_automation_id("LibraryParameters"));
            ui.parameters->set_semantic_name("组件参数或令牌值");
            ui.thumbnail = add<Simple::NativeGui::ImageViewport>(*right, {.height = 170});
            ui.thumbnail->set_roi_enabled(false);
            take(ui.thumbnail->set_automation_id("LibraryThumbnail"));
            ui.uses = add<ListBox>(*right, {.height = 100});
            take(ui.uses->set_text_field(1));
            take(ui.uses->set_automation_id("LibraryReferences"));
            take(links.add(ui.uses->selection_changed.connect(
                [this](const auto &)
                {
                    auto &u = *design_library_ui;
                    if (u.items.empty() || u.uses->selected_key().empty())
                    {
                        return;
                    }
                    auto item = u.items.at(u.selected);
                    auto row  = std::stoull(u.uses->selected_key());
                    if (row >= item.references.size())
                    {
                        return;
                    }
                    auto p = item.references[row];

                    pending.push_back(
                        [this, item, p]
                        {
                            if (index.files.at(item.declaration.file).session.document()->revision() != item.revision ||
                                !design_library_ui->versions.contains(p.file) ||
                                index.files[p.file].session.document()->revision() !=
                                    design_library_ui->versions.at(p.file))
                            {
                                note("引用清单已过期，请重新打开设计库");
                                return;
                            }
                            design_library_ui->dialog->close();
                            open(p.file, p.range, true);
                        });
                })));
            auto button = [&](str name, str id, auto callback)
            {
                auto *b = add<Button>(*tools,
                                      {
                                          .height  = 34,
                                          .padding = {12, 6}
                },
                                      name);
                take(b->set_automation_id(id));
                take(apply_fluent_button(*b, colors));
                take(links.add(b->clicked.connect(
                    [this, callback]
                    {
                        pending.push_back(callback);
                    })));
                return b;
            };
            button("刷新库", "LibraryRefresh",
                   [this]
                   {
                       design_library_ui->dialog->close();
                       show_design_library();
                   });
            button("用于拖放", "LibraryChooseTool",
                   [this]
                   {
                       auto &u = *design_library_ui;
                       if (u.rows.empty())
                       {
                           return;
                       }
                       const auto &item = u.items.at(u.selected);
                       if (!item.component)
                       {
                           return;
                       }
                       auto values = StudioProfile::parse_object(u.parameters->buffer().text());
                       if (!values)
                       {
                           take(u.state->set_text(values.error().message));
                           return;
                       }
                       std::vector<std::pair<str, str>> inputs;
                       for (const auto &[key, value] : values->items())
                       {
                           if (!value.is_string() || value.get<str>().empty())
                           {
                               take(u.state->set_text("请填写有效 GUI 表达式字符串"));
                               return;
                           }
                           inputs.emplace_back(key, value.get<str>());
                       }
                       const str key         = "component:" + item.file + ":" + item.name;
                       u.tool_arguments[key] = std::move(inputs);
                       catalog();
                       take(toolbox->set_selection({
                           {key, key}
                       }));
                       u.dialog->close();
                       note("已选择项目组件工具；拖入或添加时同时生成导入，Ctrl+Z 整体撤销");
                   });
            ui.definition =
                button("定位定义", "LibraryDefinition",
                       [this]
                       {
                           auto &u = *design_library_ui;
                           if (u.items.empty())
                           {
                               return;
                           }
                           auto item = u.items.at(u.selected);
                           if (index.files.at(item.declaration.file).session.document()->revision() != item.revision)
                           {
                               note("定义已变化，请重新打开设计库");
                               return;
                           }
                           u.dialog->close();
                           open(item.declaration.file, item.declaration.range, true);
                       });
            ui.insert  = button("插入组件", "LibraryInsert",
                                [this]
                                {
                                   insert_design_library();
                                });
            ui.preview = button("组件预览", "LibraryPreview",
                                [this]
                                {
                                    preview_design_library();
                                });
            ui.compare = button("场景对照", "LibraryCompare",
                                [this]
                                {
                                    design_library_ui->dialog->close();
                                    show_artboards();
                                });
            button("提取样式", "LibraryExtractStyle",
                   [this]
                   {
                       design_library_ui->dialog->close();
                       request_name(true);
                   });
            button("样式与状态", "LibraryStateStyles",
                   [this]
                   {
                       design_library_ui->dialog->close();
                       design_options(Options::Properties);
                   });
            ui.state = label(ui.dialog->body(), "", colors.secondary_text, 12);
            ui.state->set_wrap(true);
            take(ui.state->set_automation_id("LibraryStatus"));
            take(links.add(ui.dialog->submit_requested.connect(
                [this](u64 request)
                {
                    take(design_library_ui->dialog->complete(request, {}));
                })));
            take(links.add(ui.dialog->closed.connect(
                [this]
                {
                    auto &u = *design_library_ui;
                    if (u.scope)
                    {
                        u.scope->request_stop();
                    }
                    ++u.generation;
                    u.requested.reset();
                })));
        }
        auto &ui          = *design_library_ui;
        ui.owner          = active;
        ui.parent         = design_node;
        ui.owner_revision = index.files[*active].session.document()->revision();
        ui.items          = design_library(index);
        ui.versions.clear();
        for (size_t i = 0; i < index.files.size(); ++i)
        {
            ui.versions[i] = index.files[i].session.document()->revision();
        }
        // Tokens retain their existing project theme schema and are edited through the same source document.
        auto config = StudioProfile::read(root, fs::u8path(index.files[*active].name));
        if (config && config->contains("theme"))
        {
            const auto name = project_path(config->at("theme").get<fs::path>());
            auto       f    = std::ranges::find(index.files, name, &File::name);
            if (f == index.files.end())
            {
                auto path   = StudioProfile::local(root, fs::u8path(name));
                auto source = path ? NativeDesigner::SourceFile::open(*path)
                                   : Result<NativeDesigner::SourceFile> {std::unexpected(path.error())};
                if (source)
                {
                    index.files.push_back({name, std::move(*source)});
                    f = std::prev(index.files.end());
                }
            }
            if (f != index.files.end())
            {
                const auto values = Json::parse(f->session.document()->text(), nullptr, false);
                for (const auto group : {"light", "dark", "assets"})
                {
                    if (values.is_object() && values.contains(group) && values[group].is_object())
                    {
                        for (const auto &[key, value] : values[group].items())
                        {
                            LibraryEntry item;
                            item.name             = key;
                            item.file             = name;
                            item.token_group      = group;
                            item.token_value      = value.dump();
                            item.revision         = f->session.document()->revision();
                            item.declaration.file = size_t(f - index.files.begin());
                            for (const auto &field : inspect(index).rows)
                            {
                                if (field.kind == Kind::Resource && field.key == key)
                                {
                                    item.references.push_back(field.site);
                                }
                            }
                            item.detail = "设计令牌 · " + name + " / " + group + " / " + key + "\n值：" + value.dump() +
                                          "\n" + std::to_string(item.references.size()) + " 个已索引的直接资源引用" +
                                          (item.references.empty() ? " · 未发现引用（动态引用未知）" : "");
                            ui.items.push_back(std::move(item));
                        }
                    }
                }
            }
        }
        ui.versions.clear();
        for (size_t i = 0; i < index.files.size(); ++i)
        {
            ui.versions[i] = index.files[i].session.document()->revision();
        }
        catalog();
        take(ui.search->set_text(""));
        filter_design_library();
        take(ui.dialog->open_from(*popup_anchor));
        window.focus(ui.search->id());
    }

    void Workbench::filter_design_library()
    {
        auto            &ui = *design_library_ui;
        std::vector<str> labels;
        ui.rows.clear();
        const auto query = ui.search->buffer().text();
        for (size_t i = 0; i < ui.items.size(); ++i)
        {
            const auto &item = ui.items[i];
            if (!query.empty() && !item.name.contains(query) && !item.file.contains(query) &&
                !item.detail.contains(query))
            {
                continue;
            }
            ui.rows.push_back(i);
            labels.push_back((item.component             ? "组件 · "
                              : item.token_group.empty() ? "样式 · "
                                                         : "令牌 · ") +
                             item.name + "    " + (item.token_group.empty() ? item.file : item.token_group));
        }
        populate(*ui.entries, std::move(labels));
        if (!ui.rows.empty())
        {
            take(ui.entries->set_selected_key("0"));
            select_design_library(0);
        }
        else
        {
            take(ui.details->set_text("没有匹配项"));
            take(ui.insert->set_enabled(false));
            take(ui.definition->set_enabled(false));
            take(ui.preview->set_enabled(false));
        }
    }

    void Workbench::select_design_library(size_t row)
    {
        auto &ui = *design_library_ui;
        if (row >= ui.rows.size())
        {
            return;
        }
        ui.selected      = ui.rows[row];
        const auto &item = ui.items[ui.selected];
        ++ui.generation;
        if (ui.scope)
        {
            ui.scope->request_stop();
        }
        ui.requested.reset();
        take(ui.thumbnail->set_visibility(Visibility::Collapsed));
        take(ui.details->set_text(item.detail));
        Json values = Json::object();
        for (const auto &key : item.required)
        {
            values[key] = "";
        }
        take(ui.parameters->set_text(item.token_group.empty() ? values.dump(2) : item.token_value));
        take(ui.insert->set_enabled(item.component || !item.token_group.empty()));
        take(ui.insert->set_text(item.token_group.empty() ? "插入组件" : "修改令牌草稿"));
        take(ui.definition->set_enabled(true));
        take(ui.preview->set_enabled(item.component));
        std::vector<str> rows;
        for (const auto &p : item.references)
        {
            const auto &f    = index.files.at(p.file);
            auto        text = f.session.document()->text();
            rows.push_back(f.name + ":" +
                           std::to_string(1 + std::count(text.begin(),
                                                         text.begin() + std::min(text.size(), p.range.begin), '\n')) +
                           " · " + text.substr(p.range.begin, p.range.end - p.range.begin));
        }
        populate(*ui.uses, std::move(rows));
        take(ui.state->set_text("仅修改草稿；共享定义、实例覆盖和业务运行值分别处理。缩略图按当前草稿生成。"));
    }

    void Workbench::insert_design_library()
    {
        auto &ui = *design_library_ui;
        if (ui.rows.empty())
        {
            return;
        }
        auto item = ui.items.at(ui.selected);
        if (index.files.at(item.declaration.file).session.document()->revision() != item.revision)
        {
            take(ui.state->set_text("定义已改变，请重新打开设计库"));
            return;
        }
        if (!item.token_group.empty())
        {
            auto value = Json::parse(ui.parameters->buffer().text(), nullptr, false);
            if (value.is_discarded() || value.is_structured() || value.is_null() ||
                (item.token_group == "assets" && !value.is_string()))
            {
                take(ui.state->set_text("令牌需要非空标量 JSON 值，资源路径需要字符串"));
                return;
            }
            auto &file                        = index.files[item.declaration.file];
            auto  data                        = Json::parse(file.session.document()->text(), nullptr, false);
            data[item.token_group][item.name] = value;
            ui.dialog->close();
            open(item.declaration.file);
            auto result = replace_source(*file.session.document(), item.revision, data.dump(2) + "\n");
            if (!result)
            {
                note(result.error().message);
                return;
            }
            take(tabs.at(item.declaration.file).editor->synchronize_document());
            edited = true;
            window.invalidate_close_approval();
            note("设计令牌已写入草稿；Ctrl+Z 撤销，Ctrl+S 显式保存");
            return;
        }
        if (!ui.owner || active != ui.owner ||
            index.files[*active].session.document()->revision() != ui.owner_revision || canvas_running())
        {
            take(ui.state->set_text("插入页或选区已改变，请重新打开设计库"));
            return;
        }
        auto values = StudioProfile::parse_object(ui.parameters->buffer().text());
        if (!values)
        {
            take(ui.state->set_text(values.error().message));
            return;
        }
        std::vector<std::pair<str, str>> inputs;
        for (const auto &[key, value] : values->items())
        {
            if (!value.is_string())
            {
                take(ui.state->set_text("参数值必须是 GUI 表达式字符串"));
                return;
            }
            inputs.emplace_back(key, value.get<str>());
        }
        auto doc   = take(projection->candidate(index.files[*active]));
        auto added = insert_library_component(*doc, TypeDB::instance().snapshot(), ui.parent, index.files[*active].name,
                                              item, inputs);
        if (!added)
        {
            take(ui.state->set_text(added.error().message));
            return;
        }
        ui.dialog->close();
        commit_design(doc->text(), *added, {*added});
    }

    void Workbench::preview_design_library()
    {
        auto &ui = *design_library_ui;
        if (ui.items.empty() || ui.task)
        {
            return;
        }
        auto item = ui.items.at(ui.selected);
        if (!item.component)
        {
            return;
        }
        auto config = StudioProfile::read(root, fs::u8path(index.files.at(ui.owner.value()).name));
        auto values = StudioProfile::parse_object(ui.parameters->buffer().text());
        if (!config || !values)
        {
            take(ui.state->set_text("预览配置或组件参数不是有效对象"));
            return;
        }
        str child = item.name + " {";
        for (const auto &[key, value] : values->items())
        {
            if (!value.is_string() || value.get<str>().empty())
            {
                take(ui.state->set_text("请先为必填参数填写 GUI 表达式"));
                return;
            }
            child += " " + key + ": " + value.get<str>() + ";";
        }
        for (const auto &slot : item.slots)
        {
            child += " content " + slot + " { TextBlock { Text: " + Json(slot).dump() + "; } }";
        }
        child += " }";
        std::map<str, str> sources;
        for (const auto &f : index.files)
        {
            if (f.page() && f.present())
            {
                sources[f.name] = f.session.document()->text();
            }
        }
        const str page = "__studio_library_preview.gui";
        if (sources.contains(page))
        {
            take(ui.state->set_text("项目占用了内部缩略图入口名"));
            return;
        }
        sources[page]      = "import " + Json(item.file).dump() +
                             "; component StudioLibraryPreview { Panel { Padding: 12; " + child + " } }";
        const auto runtime = ProcessRuntimeDirectory::open({"studio.preview"});
        if (!runtime)
        {
            take(ui.state->set_text(runtime.error().message));
            return;
        }
        ui.scope              = take(TaskScope::create(app.runtime().task_environment()));
        ui.requested          = item;
        const auto generation = ++ui.generation;
        ui.task               = take(ui.scope->submit(
            [root = root, executable = static_preview_host(),
             directory = fs::path(runtime->path().path()) / ("studio-library-" + Guid {}.to_string()), page,
             config = *config, sources = std::move(sources), generation,
             software = window.statistics().renderer_api == RenderApi::Software](TaskContext &ctx)
            {
                return render_artboards(root, executable, directory, page, "StudioLibraryPreview", config, sources,
                                        {
                                            {"thumbnail", "组件缩略图", {{"width", 480}, {"height", 240}}, 1}
                },
                                        generation, software, ctx.stop.stop_token());
            }));
        take(ui.state->set_text("正在生成隔离静态缩略图；不启动业务模型"));
    }

    void Workbench::poll_design_library()
    {
        if (!design_library_ui)
        {
            return;
        }
        auto &ui = *design_library_ui;
        if (ui.task && ui.task->state() != TaskState::Pending && ui.task->state() != TaskState::Running)
        {
            auto result = ui.task->take_result();
            ui.task.reset();
            if (ui.dialog->is_open() && ui.requested && result && (*result)->generation == ui.generation)
            {
                ui.rendered       = *result;
                const auto &board = ui.rendered->boards.front();
                if (board.error.empty())
                {
                    take(ui.thumbnail->set_frame(board.image));
                    take(ui.thumbnail->set_visibility(Visibility::Visible));
                    take(ui.state->set_text("当前冻结草稿缩略图 · 480 × 240 dp"));
                }
                else
                {
                    take(ui.state->set_text(board.error));
                }
            }
            else if (ui.dialog->is_open() && !result)
            {
                take(ui.state->set_text(result.error().message));
            }
            ui.requested.reset();
        }
        if (ui.dialog->is_open())
        {
            for (const auto &[id, version] : ui.versions)
            {
                if (index.files.at(id).session.document()->revision() != version)
                {
                    if (ui.scope)
                    {
                        ui.scope->request_stop();
                    }
                    ++ui.generation;
                    ui.requested.reset();
                    take(ui.thumbnail->set_visibility(Visibility::Collapsed));
                    take(ui.state->set_text("源码已变化；刷新库后再编辑、定位或生成缩略图"));
                    break;
                }
            }
            auto l       = ui.dialog->layout();
            l.width      = std::min(1000.f, window.statistics().size.x - 32);
            l.max_height = window.statistics().size.y - 32;
            take(ui.dialog->set_layout(l));
            const auto column = std::clamp(*l.width * .3f, 160.f, 280.f);
            take(ui.columns->set_grid_columns({GridTrack::pixels(column), GridTrack::star()}));
        }
    }
} // namespace StudioProject
