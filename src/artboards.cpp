#include "workbench.hpp"
#include "artboards.hpp"
#include "canvas_protocol.hpp"
#include "profile.hpp"
#include <libsimple/core/utils/uuid.hpp>
#include <libsimple/native_gui/ui_source.hpp>
#include <format>
#include <libsimple/core/fs/runtime_directory.hpp>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;
    using Json   = nlohmann::json;
    using namespace std::chrono_literals;

    void Workbench::show_artboards()
    {
        if (!artboards)
        {
            artboards = std::make_unique<Artboards>();
            auto &ui  = *artboards;
            if (settings.artboards.is_array() && !settings.artboards.empty())
            {
                try
                {
                    ui.specs = settings.artboards.get<std::vector<ArtboardSpec>>();
                    if (!validate_artboards(ui.specs))
                    {
                        ui.specs.clear();
                    }
                }
                catch (const std::exception &)
                {
                    ui.specs.clear();
                    note("画板配置无效，已恢复默认");
                }
            }
            if (ui.specs.empty())
            {
                auto       config   = active ? StudioProfile::read(root, fs::u8path(index.files[*active].name))
                                             : Result<Json> {Json::object()};
                const auto language = config ? config->value("language", str("en")) : str("en");
                ui.specs            = {
                    {"narrow", "窄窗", {{"width", 360}, {"height", 600}, {"dark", true}, {"language", language}},  1},
                    {"wide",   "宽窗", {{"width", 760}, {"height", 600}, {"dark", false}, {"language", language}}, 1}
                };
            }
            ui.dialog = add<FormFlyout>(*body, {});
            take(ui.dialog->set_title("场景画板 · 同一草稿对照"));
            take(ui.dialog->set_automation_id("Artboards"));
            take(ui.dialog->set_apply_text("关闭"));
            take(ui.dialog->set_cancel_text("返回设计"));
            take(ui.dialog->set_layout({.width = 1160, .padding = 16, .max_height = 900}));
            take(ui.dialog->set_style({.foreground = colors.text,
                                       .background = colors.surface,
                                       .border     = colors.border,
                                       .accent     = colors.focus,
                                       .font_size  = 14}));
            take(ui.dialog->set_options(
                {.mode = OverlayMode::Popup, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            take(ui.dialog->body().set_vertical_scrollbar(ScrollBarVisibility::Visible));
            take(ui.dialog->body().set_automation_id("ArtboardScroll"));
            auto      *tools  = add<Container>(ui.dialog->body(), {.gap = 8}, Flow::Wrap);
            const auto button = [&](str text, str id, auto callback)
            {
                auto *b = add<Button>(*tools,
                                      {
                                          .height  = 34,
                                          .padding = {12, 6}
                },
                                      std::move(text));
                take(b->set_automation_id(std::move(id)));
                take(apply_fluent_button(*b, colors));
                take(links.add(b->clicked.connect(callback)));
                return b;
            };
            button("刷新全部", "RefreshArtboards",
                   [this]
                   {
                       refresh_artboards(true);
                   });
            button("添加画板", "AddArtboard",
                   [this]
                   {
                       auto &ui = *artboards;
                       if (ui.specs.size() >= 4)
                       {
                           note("最多4个画板");
                           return;
                       }
                       auto spec = ui.specs.back();
                       spec.key  = "board-" + Guid {}.to_string();
                       spec.name = "新画板";
                       ui.specs.push_back(std::move(spec));
                       refresh_artboards(true);
                   });
            button("配置场景", "ConfigureArtboards",
                   [this]
                   {
                       show_artboard_settings();
                   });
            button("删除选中板", "RemoveArtboard",
                   [this]
                   {
                       auto &ui = *artboards;
                       if (ui.specs.size() > 1)
                       {
                           ui.specs.erase(ui.specs.begin() + ui.selected);
                           ui.selected = std::min(ui.selected, ui.specs.size() - 1);
                           refresh_artboards(true);
                       }
                   });
            ui.baseline_button =
                button("设为基线", "SetArtboardBaseline",
                       [this]
                       {
                           auto &ui = *artboards;
                           if (!artboard_current() || ui.task || !ui.current ||
                               std::ranges::any_of(ui.current->boards,
                                                   [](const auto &b)
                                                   {
                                                       return !b.error.empty();
                                                   }))
                           {
                               note("需要当前全部画板成功");
                               return;
                           }
                           size_t metadata = 0, pixels = 0;
                           for (const auto &board : ui.current->boards)
                           {
                               metadata += board.view.dump().size() + Json(board.structure).dump().size() +
                                           Json(board.problems).dump().size() + Json(board.ambiguous).dump().size() +
                                           Json(board.spec).dump().size() + board.conditions.size();
                               for (const auto &issue : board.analysis.issues)
                               {
                                   metadata += sizeof(issue) + issue.detail.size();
                               }
                               metadata += board.analysis.boxes.size() * sizeof(LayoutBox);
                               pixels += board.image.pixels.size();
                           }
                           if (metadata > 16 * 1024 * 1024 || pixels > 64 * 1024 * 1024)
                           {
                               note("基线元数据或图片超过16/64MiB预算");
                               return;
                           }
                           ui.baseline = ui.current->boards;
                           ui.displayed.clear();
                           update_artboard_cards();
                           note("已保留当前场景基线；源码未保存");
                       });
            ui.status = label(ui.dialog->body(), "等待当前草稿", colors.secondary_text);
            ui.status->set_wrap(true);
            take(ui.status->set_automation_id("ArtboardStatus"));
            ui.cards = add<Container>(ui.dialog->body(), {.gap = 12}, Flow::Grid);
            for (size_t i = 0; i < 4; ++i)
            {
                Artboards::Card card;
                card.body = add<Container>(*ui.cards, {.padding = 12, .gap = 8});
                take(card.body->set_style({.background = colors.canvas, .border = colors.border, .border_width = 1}));
                card.title = label(*card.body, "", colors.text, 15, 600);
                take(card.title->set_automation_id("ArtboardTitle" + std::to_string(i)));
                card.title->set_wrap(true);
                auto *actions = add<Container>(*card.body, {.gap = 8}, Flow::Row);
                auto *edit    = add<Button>(*actions,
                                            {
                                                .height  = 32,
                                                .padding = {10, 6}
                },
                                            "配置此板");
                take(edit->set_automation_id("EditArtboard" + std::to_string(i)));
                take(apply_fluent_button(*edit, colors));
                take(links.add(edit->clicked.connect(
                    [this, i]
                    {
                        artboards->selected = i;
                        show_artboard_settings();
                    })));
                auto *refresh = add<Button>(*actions,
                                            {
                                                .height  = 32,
                                                .padding = {10, 6}
                },
                                            "刷新此板");
                take(refresh->set_automation_id("RefreshArtboard" + std::to_string(i)));
                take(apply_fluent_button(*refresh, colors));
                take(links.add(refresh->clicked.connect(
                    [this, i]
                    {
                        const bool reuse = artboard_current();
                        refresh_artboards(true);
                        if (reuse)
                        {
                            artboards->only = i;
                        }
                    })));
                card.state = label(*card.body, "", colors.secondary_text);
                take(card.state->set_automation_id("ArtboardState" + std::to_string(i)));
                card.state->set_wrap(true);
                card.image = add<Simple::NativeGui::ImageViewport>(*card.body, {.height = 260});
                take(card.image->set_automation_id("ArtboardImage" + std::to_string(i)));
                card.image->set_roi_enabled(false);
                take(links.add(card.image->input.connect(
                    [this, i, image = card.image](InputEvent &event)
                    {
                        auto &press = artboards->slots[i].press;
                        if (event.kind == InputEvent::Kind::Down)
                        {
                            press = event.position;
                            return;
                        }
                        if (event.kind == InputEvent::Kind::Cancel)
                        {
                            press.reset();
                            return;
                        }
                        if (event.kind != InputEvent::Kind::Up || !press)
                        {
                            return;
                        }
                        const auto start = *press;
                        press.reset();
                        if (std::abs(start.x - event.position.x) > 3 || std::abs(start.y - event.position.y) > 3)
                        {
                            return;
                        }
                        const auto pixel = image->sample_pixel(event.position);
                        if (!pixel || !artboard_current() || i >= artboards->current->boards.size())
                        {
                            return;
                        }
                        const auto  batch = artboards->current;
                        const auto &board = batch->boards[i];
                        if (!board.error.empty())
                        {
                            return;
                        }
                        const float scale = board.view.at("scale").get<float>();
                        NodeId      hit {};
                        float       area = std::numeric_limits<float>::max();
                        for (const auto &value : board.view.at("nodes"))
                        {
                            const auto  node = value.get<DiagnosticNode>();
                            const Point dp {pixel->x / scale, pixel->y / scale};
                            if (node.origin.source.file.empty() || !node.has_layout ||
                                node.visibility != Visibility::Visible || !node.bounds.contains(dp) ||
                                !node.clip.contains(dp))
                            {
                                continue;
                            }
                            if (node.bounds.width * node.bounds.height < area)
                            {
                                hit  = node.id;
                                area = node.bounds.width * node.bounds.height;
                            }
                        }
                        if (hit)
                        {
                            const auto generation = batch->generation;
                            pending.push_back(
                                [this, i, hit, batch, generation]
                                {
                                    if (artboards->current != batch || artboards->generation != generation ||
                                        !artboard_current())
                                    {
                                        note("画板结果已过期");
                                        return;
                                    }
                                    locate_artboard_node(i, hit);
                                });
                            event.handle();
                        }
                    })));
                card.selection = label(*card.body, "", colors.secondary_text);
                card.selection->set_wrap(true);
                take(card.selection->set_automation_id("ArtboardSelection" + std::to_string(i)));
                card.comparison = label(*card.body, "", colors.secondary_text);
                card.comparison->set_wrap(true);
                take(card.comparison->set_automation_id("ArtboardComparison" + std::to_string(i)));
                card.issues = add<ListBox>(*card.body, {.height = 90});
                take(card.issues->set_text_field(1));
                take(card.issues->set_automation_id("ArtboardIssues" + std::to_string(i)));
                take(links.add(card.issues->activated.connect(
                    [this, i](const str &key)
                    {
                        locate_artboard_issue(i, std::stoul(key));
                    })));
                ui.slots.push_back(card);
            }
            take(links.add(ui.dialog->submit_requested.connect(
                [this](u64 id)
                {
                    take(artboards->dialog->complete(id, ""));
                })));
        }
        take(artboards->dialog->open_from(*popup_anchor));
        refresh_artboards(true);
    }

    void Workbench::refresh_artboards(bool force)
    {
        if (!artboards)
        {
            return;
        }
        auto &ui = *artboards;
        schedule_checkpoint();
        if (!active || !current_design() || !preview || canvas_running())
        {
            take(ui.status->set_text("请选择静态GUI设计；运行宿主不参与场景画板"));
            return;
        }
        ui.only.reset();
        ui.dirty     = true;
        ui.requested = true;
        ui.due       = force ? SteadyClock::now() : SteadyClock::now() + 500ms;
        ++ui.generation;
        if (ui.task)
        {
            ui.scope->request_stop();
        }
        take(ui.status->set_text("场景已过期，正在准备同一版本草稿"));
        take(ui.baseline_button->set_enabled(false));
    }

    void Workbench::poll_artboards()
    {
        if (!artboards)
        {
            return;
        }
        auto &ui = *artboards;
        if (ui.task && ui.task->state() != TaskState::Pending && ui.task->state() != TaskState::Running)
        {
            auto result = ui.task->take_result();
            ui.task.reset();
            ui.scope.reset();
            if (result && (*result)->generation == ui.generation && ui.dialog->is_open())
            {
                auto previous = ui.current;
                if (previous)
                {
                    for (auto &next : (*result)->boards)
                    {
                        if (!next.error.empty())
                        {
                            auto old = std::ranges::find_if(previous->boards,
                                                            [&](const auto &item)
                                                            {
                                                                return item.spec.key == next.spec.key;
                                                            });
                            if (old != previous->boards.end() && old->image.owner)
                            {
                                next.image = old->image;
                            }
                        }
                    }
                }
                ui.current = std::move(*result);
                ui.dirty   = false;
                if (!artboard_current())
                {
                    refresh_artboards();
                }
                ui.message = "同一冻结草稿 · 批次 " + std::to_string(ui.generation);
                update_artboard_cards();
            }
            else if (!ui.requested)
            {
                ui.message = result ? "旧批次已丢弃" : result.error().message;
                take(ui.status->set_text(ui.message));
            }
        }
        if (!ui.dialog->is_open())
        {
            if (ui.task)
            {
                ui.scope->request_stop();
            }
            ui.requested = false;
            return;
        }
        const auto now = SteadyClock::now();
        if (now - ui.checked > 500ms)
        {
            ui.checked = now;
            bool changed =
                !active || ui.page != index.files[*active].name || !preview || ui.component != preview->component;
            if (!changed)
            {
                for (const auto &f : index.files)
                {
                    if (f.page() && f.present())
                    {
                        auto it = ui.revisions.find(f.name);
                        if (it == ui.revisions.end() || it->second != f.session.document()->revision())
                        {
                            changed = true;
                            break;
                        }
                    }
                }
                changed = changed || std::ranges::count_if(index.files,
                                                           [](const auto &f)
                                                           {
                                                               return f.page() && f.present();
                                                           }) != ui.revisions.size();
            }
            auto config = active ? StudioProfile::read(root, fs::u8path(index.files[*active].name))
                                 : Result<Json> {StudioProfile::invalid("无活动页")};
            if (!config)
            {
                if (!ui.profile_invalid)
                {
                    ++ui.generation;
                    if (ui.scope)
                    {
                        ui.scope->request_stop();
                    }
                }
                ui.profile_invalid = true;
                ui.dirty           = true;
                ui.requested       = false;
                ui.message         = "预览配置无效：" + config.error().message + "；修复后将重新渲染";
                take(ui.status->set_text(ui.message));
            }
            else
            {
                if (ui.config != *config || ui.profile_invalid)
                {
                    changed = true;
                }
                ui.profile_invalid = false;
            }
            if (ui.current && !ui.dirty)
            {
                for (const auto &[path, observation] : ui.current->frozen->dependencies)
                {
                    auto current = observe_file(Path {path.native()});
                    if (!current || !same_file_observation(observation, *current))
                    {
                        changed = true;
                        break;
                    }
                }
            }
            if (config && changed && !ui.requested)
            {
                refresh_artboards();
            }
        }
        if (ui.requested && !ui.task && now >= ui.due && active && current_design() && preview && !canvas_running())
        {
            if (ui.only)
            {
                const bool dirty      = ui.dirty;
                const auto generation = ui.generation;
                ui.dirty              = false;
                ui.generation         = ui.current ? ui.current->generation : 0;
                const bool reusable   = artboard_current();
                ui.dirty              = dirty;
                ui.generation         = generation;
                if (!reusable)
                {
                    ui.only.reset();
                }
            }
            ui.requested = false;
            auto config  = StudioProfile::read(root, fs::u8path(index.files[*active].name));
            if (!config)
            {
                take(ui.status->set_text(config.error().message));
                return;
            }
            ui.config    = *config;
            ui.page      = index.files[*active].name;
            ui.component = preview->component;
            std::map<str, str> sources;
            ui.revisions.clear();
            for (const auto &f : index.files)
            {
                if (f.page() && f.present())
                {
                    sources[f.name]      = f.session.document()->text();
                    ui.revisions[f.name] = f.session.document()->revision();
                }
            }
            ui.scope           = take(TaskScope::create(app.runtime().task_environment()));
            const auto runtime = ProcessRuntimeDirectory::open({"studio.preview"});
            if (!runtime)
            {
                take(ui.status->set_text(runtime.error().message));
                return;
            }
            const auto directory = fs::path(runtime->path().path()) / ("studio-boards-" + Guid {}.to_string());
            ui.task              = take(ui.scope->submit(
                [root       = root,
                 executable = fs::path((take(current_module_path()).parent() / "simple-studio-preview").path()),
                 directory, page = ui.page, component = ui.component, config = *config, sources = std::move(sources),
                 specs = ui.specs, generation = ui.generation,
                 software = window.statistics().renderer_api == RenderApi::Software,
                 previous = ui.only ? ui.current : nullptr, only = ui.only](TaskContext &ctx)
                {
                    return render_artboards(root, executable, directory, page, component, config, sources, specs,
                                            generation, software, ctx.stop.stop_token(), previous, only);
                }));
            take(ui.status->set_text("正在渲染批次 " + std::to_string(ui.generation) + " · 旧图仅供参考"));
        }
        auto layout       = ui.dialog->layout();
        layout.width      = std::min(1160.f, window.statistics().size.x - 32);
        layout.max_height = window.statistics().size.y - 32;
        take(ui.dialog->set_layout(layout));
        const bool narrow = layout.width < 1000;
        take(ui.cards->set_grid_columns(narrow ? std::vector<GridTrack> {GridTrack::star()}
                                               : std::vector<GridTrack> {GridTrack::star(), GridTrack::star()}));
        for (size_t i = 0; i < ui.slots.size(); ++i)
        {
            auto l   = ui.slots[i].body->layout();
            l.column = unsigned(narrow ? 0 : i % 2);
            l.row    = unsigned(narrow ? i : i / 2);
            take(ui.slots[i].body->set_layout(l));
            take(ui.slots[i].body->set_visibility(i < ui.specs.size() ? Visibility::Visible : Visibility::Collapsed));
        }
        update_artboard_cards();
    }

    void Workbench::update_artboard_cards()
    {
        auto &ui = *artboards;
        if (!ui.current)
        {
            return;
        }
        const auto display = std::format("{}:{}:{}:{}:{}", ui.current->generation, ui.generation, ui.dirty, design_node,
                                         active ? index.files[*active].session.document()->revision() : 0);
        if (ui.displayed == display)
        {
            return;
        }
        ui.displayed = display;

        take(ui.status->set_text(ui.profile_invalid ? ui.message
                                 : ui.dirty         ? "旧批次 · 当前草稿或配置已变化"
                                                    : ui.message));
        take(ui.baseline_button->set_enabled(!ui.dirty && !ui.task &&
                                             std::ranges::all_of(ui.current->boards,
                                                                 [](const auto &b)
                                                                 {
                                                                     return b.error.empty();
                                                                 })));
        for (size_t i = 0; i < ui.current->boards.size() && i < ui.slots.size(); ++i)
        {
            auto       &card  = ui.slots[i];
            const auto &board = ui.current->boards[i];
            if (!board.error.empty())
            {
                take(card.title->set_text(board.spec.name + " · 场景失败"));
            }
            else
            {
                take(card.title->set_text(
                    std::format("{} · {}×{} dp · 模拟比例 {} · {} · {}", board.spec.name,
                                board.view.at("width").get<int>(), board.view.at("height").get<int>(), board.spec.scale,
                                board.spec.overrides.value("dark", ui.config.value("dark", false)) ? "深色" : "浅色",
                                board.spec.overrides.value("language", ui.config.value("language", str("en"))))));
            }
            take(card.state->set_text(board.error.empty()
                                          ? std::format("{}批次 {} · 成功帧 {} · {}项检查{}", ui.dirty ? "旧" : "当前",
                                                        ui.current->generation, board.view.at("frame").get<u64>(),
                                                        board.analysis.issues.size(),
                                                        board.analysis.partial ? " · 部分未知" : "")
                                          : "失败 · " + board.error));
            if (!board.error.empty())
            {
                if (board.image.owner && (!card.image->frame() || card.image->frame()->owner != board.image.owner))
                {
                    take(card.image->set_frame(board.image));
                }
                if (!board.image.owner)
                {
                    card.image->clear();
                }
                take(card.image->set_annotations({}));
                take(card.selection->set_text(board.image.owner ? "失败卡保留上一成功帧；来源已过期"
                                                                : "此画板尚无成功帧"));
                populate(*card.issues, {});
                card.rows.clear();
                take(card.comparison->set_text("失败结果不参与比较"));
                continue;
            }
            if (!board.image.owner)
            {
                card.image->clear();
                populate(*card.issues, {});
                card.rows.clear();
                take(card.comparison->set_text("失败结果不参与比较"));
                take(card.selection->set_text(""));
                continue;
            }
            if (!card.image->frame() || card.image->frame()->owner != board.image.owner)
            {
                take(card.image->set_frame(board.image));
            }
            std::vector<str> rows;
            for (const auto &issue : board.analysis.issues)
            {
                rows.push_back((issue.warning ? "⚠ " : "· ") + issue.detail);
            }
            if (card.rows != rows)
            {
                populate(*card.issues, rows);
                card.rows = std::move(rows);
            }
            str                          selected = "无对应选区";
            std::vector<ImageAnnotation> annotations;
            if (active && design_node && !ui.dirty)
            {
                const auto snapshot = index.files[*active].session.document()->snapshot();
                if (snapshot && design_node <= snapshot->nodes.size())
                {
                    std::vector<DiagnosticNode> matches;
                    for (const auto &value : board.view.at("nodes"))
                    {
                        const auto node = value.get<DiagnosticNode>();
                        if (node.origin.source.file == index.files[*active].name &&
                            node.origin.source_digest == snapshot->digest &&
                            node.origin.source_begin == snapshot->nodes[design_node - 1].declaration.begin)
                        {
                            matches.push_back(node);
                        }
                    }
                    if (matches.size() == 1)
                    {
                        const auto &node = matches.front();
                        selected = std::format("选中 {} · {:.1f}×{:.1f} dp", node.origin.name, node.bounds.width,
                                               node.bounds.height);
                        const float scale = board.view.at("scale").get<float>();
                        annotations.push_back({
                            "selected",
                            ImageAnnotationKind::Rectangle,
                            {node.bounds.x * scale, node.bounds.y * scale, node.bounds.width * scale,
                                         node.bounds.height * scale},
                            node.origin.name,
                            colors.focus
                        });
                    }
                    else if (matches.size() > 1)
                    {
                        selected = "重复实例 · 无法唯一标记";
                    }
                }
            }
            take(card.selection->set_text(selected));
            take(card.image->set_annotations(std::move(annotations)));
            auto baseline   = std::ranges::find_if(ui.baseline,
                                                   [&](const auto &b)
                                                   {
                                                     return b.spec.key == board.spec.key;
                                                   });
            str  comparison = "未设置基线";
            if (baseline != ui.baseline.end())
            {
                if (baseline->conditions != board.conditions)
                {
                    comparison = "条件变化，不可比较";
                }
                else
                {
                    size_t pixels = 0;
                    for (size_t p = 0; p < board.image.pixels.size(); p += 4)
                    {
                        pixels += !std::equal(board.image.pixels.begin() + p, board.image.pixels.begin() + p + 4,
                                              baseline->image.pixels.begin() + p);
                    }
                    auto old_structure = baseline->structure, new_structure = board.structure;
                    auto old_problems = baseline->problems, new_problems = board.problems;
                    auto ambiguous = baseline->ambiguous;
                    ambiguous.insert(board.ambiguous.begin(), board.ambiguous.end());
                    for (const auto &key : ambiguous)
                    {
                        old_structure.erase(key);
                        new_structure.erase(key);
                        std::erase_if(old_problems,
                                      [&](const auto &p)
                                      {
                                          return p.first.starts_with(key + ":");
                                      });
                        std::erase_if(new_problems,
                                      [&](const auto &p)
                                      {
                                          return p.first.starts_with(key + ":");
                                      });
                    }
                    comparison = std::format("同条件基线 · {}像素变化 · 结构{} · 问题{} · 未配对{}", pixels,
                                             old_structure == new_structure ? "相同" : "变化",
                                             old_problems == new_problems ? "相同" : "变化",
                                             ambiguous.size() + board.unmatched + baseline->unmatched);
                    if (board.analysis.partial || baseline->analysis.partial)
                    {
                        comparison += " · 问题仅比较已纳入证据，部分未知";
                    }
                }
            }
            take(card.comparison->set_text(comparison));
        }
    }

    bool Workbench::artboard_current() const
    {
        if (!artboards || artboards->dirty || !artboards->current || !active || !current_design() || !preview ||
            canvas_running())
        {
            return false;
        }
        const auto &ui = *artboards;
        if (ui.page != index.files[*active].name || ui.component != preview->component ||
            ui.current->generation != ui.generation)
        {
            return false;
        }
        size_t count = 0;
        for (const auto &file : index.files)
        {
            if (file.page() && file.present())
            {
                ++count;
                const auto it = ui.revisions.find(file.name);
                if (it == ui.revisions.end() || it->second != file.session.document()->revision())
                {
                    return false;
                }
            }
        }
        if (count != ui.revisions.size())
        {
            return false;
        }
        auto config = StudioProfile::read(root, fs::u8path(ui.page));
        if (!config || *config != ui.config)
        {
            return false;
        }
        for (const auto &[path, observation] : ui.current->frozen->dependencies)
        {
            auto now = observe_file(Path {path.native()});
            if (!now || !same_file_observation(observation, *now))
            {
                return false;
            }
        }
        return true;
    }

    void Workbench::locate_artboard_issue(size_t board, size_t issue)
    {
        if (!artboard_current() || board >= artboards->current->boards.size())
        {
            note("旧场景只读，请刷新");
            return;
        }
        const auto &image = artboards->current->boards[board];
        if (issue >= image.analysis.issues.size())
        {
            return;
        }
        const auto                          report = image.analysis.issues[issue];
        auto                               &ui     = *artboards;
        const auto                          nodes  = image.view.at("nodes").get<std::vector<DiagnosticNode>>();
        // Traverse the real accepted parent chain; a fixed Grid track is a
        // stronger explanation than the clipped button's caption declaration.
        auto                                target = std::ranges::find(nodes, report.node, &DiagnosticNode::id);
        std::vector<const DiagnosticNode *> ancestors;
        for (auto node = target; node != nodes.end() && ancestors.size() < 128;
             node      = std::ranges::find(nodes, node->parent, &DiagnosticNode::id))
        {
            ancestors.push_back(&*node);
            if (!node->parent)
            {
                break;
            }
        }
        const auto locate = [&](const DiagnosticNode &node, const str &name)
        {
            for (const auto &property : node.properties)
            {
                if (property.name != name || !property.declaration.line || !property.declaration.column)
                {
                    continue;
                }
                const auto file = std::ranges::find(index.files, property.declaration.file, &File::name);
                if (file == index.files.end() || !file->present())
                {
                    continue;
                }
                const auto  source  = file->session.document()->snapshot();
                const auto &digests = image.view.at("sources");
                if (!source || !digests.contains(file->name) || digests.at(file->name) != source->digest)
                {
                    continue;
                }
                size_t offset = 0;
                for (u32 line = 1; line < property.declaration.line && offset != str::npos; ++line)
                {
                    offset = source->text.find('\n', offset);
                    if (offset != str::npos)
                    {
                        ++offset;
                    }
                }
                if (offset == str::npos || property.declaration.column - 1 > source->text.size() - offset)
                {
                    continue;
                }
                offset += property.declaration.column - 1;
                if (source->text.compare(offset, name.size(), name) != 0)
                {
                    continue;
                }
                ui.dialog->close();
                open(size_t(file - index.files.begin()), UiSourceRange {offset, offset + name.size()}, true);
                return true;
            }
            return false;
        };
        for (const auto *node : ancestors)
        {
            if (locate(*node, "ColumnSpec") || locate(*node, "RowSpec"))
            {
                return;
            }
        }
        for (const auto *node : ancestors)
        {
            for (const auto &name :
                 {"Width", "MaxWidth", "MinWidth", "Height", "MaxHeight", "Padding", "Margin", "Gap"})
            {
                if (locate(*node, name))
                {
                    return;
                }
            }
        }
        locate_artboard_node(board, report.node);
    }

    void Workbench::locate_artboard_node(size_t board, NodeId live)
    {
        auto &ui = *artboards;
        if (!artboard_current() || ui.task || board >= ui.current->boards.size())
        {
            note("旧场景只读，请刷新");
            return;
        }
        const auto &image = ui.current->boards[board];
        const auto  nodes = image.view.at("nodes").get<std::vector<DiagnosticNode>>();
        const auto  found = std::ranges::find(nodes, live, &DiagnosticNode::id);
        if (found == nodes.end() || found->origin.source.file.empty())
        {
            return;
        }
        const auto &node = *found;
        if (std::ranges::count_if(nodes,
                                  [&](const auto &n)
                                  {
                                      return n.origin.source.file == node.origin.source.file &&
                                             n.origin.source_begin == node.origin.source_begin;
                                  }) != 1)
        {
            note("重复模板实例，请在源码编辑共享定义");
            return;
        }
        auto file = std::ranges::find(index.files, node.origin.source.file, &File::name);
        if (file == index.files.end())
        {
            return;
        }
        const auto source = file->session.document()->snapshot();
        if (!source || source->digest != node.origin.source_digest)
        {
            note("来源版本已变化");
            return;
        }
        auto declaration = std::ranges::find(source->nodes, node.origin.source_begin,
                                             [](const auto &n)
                                             {
                                                 return n.declaration.begin;
                                             });
        if (declaration == source->nodes.end())
        {
            return;
        }
        ui.selected = board;
        open(size_t(file - index.files.begin()), declaration->type_range, true);
        ui.displayed.clear();
    }
} // namespace StudioProject
