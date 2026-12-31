#ifdef STUDIO_MARKDOWN_VIEW
#include <libsimple/native_gui/markdown_view.hpp>
#endif
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <libsimple/native_gui/fluent.hpp>
#include <libsimple/native_gui/inspection_client.hpp>
#include <libsimple/native_gui/automation_endpoint.hpp>
#include <libsimple/native_gui/vulkan_backend.hpp>
#include <libsimple/native_gui/gpu_controls.hpp>
#include <libsimple/native_gui/selection.hpp>
#include <libsimple/native_gui/tree.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include "widgets.hpp"
#include "source_panel.hpp"
#include "preview.hpp"
#include "workbench.hpp"
#ifdef STUDIO_ASSISTANT_BROWSER
#include "assistant_panel.hpp"
#endif
#include <libsimple/platform/system_font.hpp>
#include "record.hpp"
#include "trace.hpp"
#include "input.hpp"
#include "frame_export.hpp"
#include "frame_panel.hpp"
#include "trace_panel.hpp"
#include <algorithm>
#include <charconv>
#include <deque>
#include <clocale>
#include <fstream>
#include <nlohmann/json.hpp>
#include <iostream>

using namespace Simple;
using namespace Simple::NativeGui;
using namespace std::chrono_literals;

namespace
{
    using namespace StudioUi;
    str frame_report_path;

    struct Subtree
    {
        WindowId   window {};
        TreeNodeId root {};

        bool parse(std::string_view value)
        {
            auto number = [](std::string_view part, u64 &out)
            {
                const auto end     = part.data() + part.size();
                auto [next, error] = std::from_chars(part.data(), end, out);
                return error == std::errc {} && next == end && out;
            };
            const auto first = value.find(':');
            const auto last  = value.rfind(':');
            u64        id {};
            if (first == last || !number(value.substr(0, first), id) ||
                !number(value.substr(first + 1, last - first - 1), root.high) ||
                !number(value.substr(last + 1), root.low))
            {
                return false;
            }
            window = static_cast<WindowId>(id);
            return u64(window) == id;
        }
    };

    struct Sample
    {
        std::shared_ptr<InspectionClient> client;
        std::vector<WindowId>             windows;
        std::optional<InspectionTree>     tree;
        std::optional<TreeNodeId>         picked;
        std::optional<LayoutTrace>        trace;
        u64                               input_session {};
        bool                              highlighted {};
        std::optional<InputTraceSnapshot> input;
        u64                               frame_session {}, frame_input_session {};
        std::optional<FrameTraceSnapshot> frames;
        TreeNodeId                        focused_root {};
    };

    Result<Sample> read_target(std::shared_ptr<InspectionClient> client, const str &application, const str &endpoint,
                               WindowId preferred, Subtree subtree, StopToken stop, std::optional<StopToken> picking,
                               std::optional<AutomationNode> failure, bool project)
    {
        std::optional<TreeNodeId> picked;
        if (picking)
        {
            auto result = client->pick(preferred, SteadyClock::now() + 30s, *picking);
            if (!result)
            {
                return std::unexpected(result.error());
            }
            picked = *result;
            if (!picked)
            {
                return Sample {};
            }
        }
        const auto deadline = SteadyClock::now() + 5s;
        if (!client)
        {
            auto opened = InspectionClient::connect(application, endpoint, deadline, stop);
            if (!opened)
            {
                return std::unexpected(opened.error());
            }
            client = std::move(*opened);
        }
        auto windows = client->targets(deadline, stop);
        if (!windows)
        {
            return std::unexpected(windows.error());
        }
        Sample result {std::move(client), std::move(*windows), {}, picked};
        if (subtree.root.low && std::ranges::find(result.windows, subtree.window) == result.windows.end())
        {
            return std::unexpected(Error {ErrorKind::Stale, "studio", 0, "Inspection window closed"});
        }
        if (!result.windows.empty())
        {
            const auto id   = std::ranges::find(result.windows, preferred) == result.windows.end()
                                  ? result.windows.front()
                                  : preferred;
            auto       tree = result.client->inspect_subtree(id, subtree.root, deadline, stop);
            if (!tree)
            {
                return std::unexpected(tree.error());
            }
            // A large window can omit the actual regression or pick target. Request a
            // new, independent sample instead of splicing nodes from different frames.
            if (project && tree->truncated && id == preferred)
            {
                auto focus = picked;
                if (failure && failure->window == id)
                {
                    focus = TreeNodeId {failure->scene, failure->node};
                }
                if (focus && focus->high == tree->scene)
                {
                    auto branch = result.client->inspect_subtree(id, *focus, deadline, stop);
                    if (branch)
                    {
                        result.focused_root = *focus;
                        tree                = std::move(branch);
                    }
                    else if (branch.error().kind != ErrorKind::NotFound && branch.error().kind != ErrorKind::Stale)
                    {
                        return std::unexpected(branch.error());
                    }
                }
            }
            result.tree = std::move(*tree);
        }
        return result;
    }

    Result<Sample> capture_input(InspectionClient &client, WindowId window, TreeNodeId target, u64 session,
                                 bool highlighted, StopToken stop)
    {
        const auto deadline = SteadyClock::now() + 3s;
        if (!session)
        {
            auto started = client.start_input_trace(window, target.high, deadline, stop);
            if (!started)
            {
                return std::unexpected(started.error());
            }
            auto outline = client.highlight(window, target, deadline, stop);
            if (!outline && outline.error().kind != ErrorKind::PermissionDenied &&
                outline.error().kind != ErrorKind::Conflict && outline.error().kind != ErrorKind::NotFound)
            {
                return std::unexpected(outline.error());
            }
            return Sample {.input_session = *started, .highlighted = bool(outline)};
        }
        auto result = client.stop_input_trace(window, target.high, session, deadline, stop);
        if (highlighted)
        {
            auto clear = client.highlight(window, {target.high, 0}, deadline, stop);
            if (!clear)
            {
                return std::unexpected(clear.error());
            }
        }
        if (!result)
        {
            return std::unexpected(result.error());
        }
        return Sample {.input = std::move(*result)};
    }

    class Studio
    {
        Application                         &app;
        Window                              &host_window;
        StudioProject::Workbench            *workbench;
        bool                                 pinned {}, docked {};
        std::optional<AutomationNode>        failure_target;
        FluentPalette                        colors;
        Subtree                              subtree;
        std::shared_ptr<TaskScope>           scope;
        std::optional<TaskHandle<Sample>>    task;
        TaskCompletionConnection             completion;
        ConnectionGroup                      links;
        Sample                               current;
        std::filesystem::path                project;
        std::unique_ptr<StudioSource::Panel> source_panel;
        std::optional<bool>                  source_request;
        bool                                 cancelling {};
        std::optional<StopSource>            interaction;
        bool                                 tracing {}, input_pending {}, frame_pending {};
        Button                              *frame_button {};
        std::unique_ptr<FramePanel>          frame_panel;
        Button                              *input_button {};
        Button                              *trace_button {};
        std::unique_ptr<TracePanel>          trace_panel;

        std::vector<NodeId> history;

        struct Step
        {
            TreeNodeId                id;
            std::optional<TreeNodeId> parent;
            u64                       index;
            bool                      expand;
        };

        std::deque<Step>   reveal;
        std::optional<u64> pending_rank;
        TextBox           *application {}, *endpoint {};
        Button            *connect {}, *refresh {}, *disconnect {}, *pick {}, *up {}, *back {};
        ComboBox          *windows {};
        TreeView          *tree {};
        Container         *details {};
        TextBlock *state {}, *status {}, *empty {}, *title {}, *hint {}, *summary {}, *parent {}, *source {}, *stamp {},
            *overlay {};
        std::array<std::array<TextBlock *, 4>, 3> cells {};
        std::array<TextBlock *, 7>                declaration {};
        bool                                      verbose {};

        TextBox *field(Container &bar, str title, str value, float flex)
        {
            auto *group = add<Container>(bar, {.gap = 6, .flex = flex});
            label(*group, title, colors.secondary_text, 14);
            auto *box = add<TextBox>(*group, {.height = 40, .padding = 9});
            box->set_semantics(title, Role::TextBox);
            take(box->set_style({.background = colors.surface, .border = colors.border, .border_width = 1}));
            take(box->set_text(std::move(value)));
            return box;
        }

        Button *button(Container &bar, str name, bool primary, auto action)
        {
            auto *item = add<Button>(bar,
                                     {
                                         .width              = 86,
                                         .height             = 40,
                                         .padding            = {26, 7},
                                         .vertical_alignment = Alignment::End
            },
                                     std::move(name));
            take(apply_fluent_button(*item, colors, primary));
            take(links.add(item->clicked.connect(std::move(action))));
            return item;
        }

        TextBlock *property(Container &panel, str name, bool wrap = false)
        {
            auto *row = add<Container>(panel, {.min_height = 25, .gap = 8}, Flow::Grid);
            take(row->set_grid_rows({GridTrack::automatic()}));
            take(row->set_grid_columns({GridTrack::pixels(112), GridTrack::star()}));
            label(*row, std::move(name), colors.secondary_text, 14, 400,
                  {.width = 112, .vertical_alignment = Alignment::Center});
            auto *value = label(*row, "—", colors.text, 14, 400, {.flex = 1, .vertical_alignment = Alignment::Center});
            value->set_wrap(wrap);
            value->set_scroll_on_overflow(!wrap);
            return value;
        }

        void build_details(Container &content)
        {
            auto *panel = add<Container>(content, {.padding = 16, .gap = 10}, Flow::Grid);
            take(panel->set_grid_columns({GridTrack::star()}));
            take(panel->set_grid_rows({GridTrack::pixels(40), GridTrack::star()}));
            take(panel->set_style({.background = colors.surface}));
            auto *tools = add<Container>(*panel, {.gap = 8}, Flow::Grid);
            take(tools->set_grid_columns({GridTrack::star(), GridTrack::pixels(86), GridTrack::pixels(86)}));
            title =
                label(*tools, "布局检查", colors.text, 17, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
            title->set_scroll_on_overflow(true);
            up      = button(*tools, "父级", false,
                             [this]
                             {
                            navigate(false);
                             });
            back    = button(*tools, "返回", false,
                             [this]
                             {
                              navigate(true);
                             });
            hint    = label(*panel, "从左侧选择控件，或使用拾取查看布局。", colors.secondary_text, 15, 400,
                            {
                                .margin = {0, 12},
                                .row    = 1,
                                .column = 0
            });
            details = add<Container>(*panel,
                                     {
                                         .padding = {5, 4},
                                         .gap     = 0,
                                         .row     = 1,
                                         .column  = 0
            },
                                     Flow::Scroll);
            details->set_focusable(true);
            details->set_semantics("布局详情", Role::Group);
            details->set_auto_hide_scroll_bars(false);
            details->set_overlay_scroll_bars(false);
            if (!project.empty())
            {
                source_panel = std::make_unique<StudioSource::Panel>(
                    *details, host_window, project, colors,
                    [this](bool save)
                    {
                        if (!selected() || task || save != source_panel->pending())
                        {
                            return;
                        }
                        details->set_scroll({});
                        load({}, save ? Action::Publish : Action::Locate);
                    },
                    [this](str text)
                    {
                        feedback(std::move(text));
                    },
                    workbench != nullptr);
            }
            trace_panel  = std::make_unique<TracePanel>(*details, colors, verbose);
            frame_panel  = std::make_unique<FramePanel>(*details, colors,
                                                        [this](size_t index)
                                                        {
                                                           show_frame(index);
                                                        });
            auto section = [&](str name, str note)
            {
                auto *row = add<Container>(*details, {.height = 34, .gap = 6}, Flow::Row);
                label(*row, std::move(name), colors.accent, 15, 600,
                      {.flex = 1, .vertical_alignment = Alignment::Center});
                label(*row, std::move(note), colors.secondary_text, 13, 400, {.vertical_alignment = Alignment::Center});
            };
            section("已接纳几何", "客户区  ·  dp");
            auto *table = add<Container>(*details, {
                                                       .padding = {8, 4},
                                                       .gap     = 0
            });
            take(table->set_style({.background = colors.canvas}));
            const char *rows[]    = {"", "边界", "裁剪框", "交集"};
            const char *columns[] = {"X", "Y", "宽", "高"};
            for (int i = 0; i < 4; ++i)
            {
                auto *row = add<Container>(*table, {.height = 24, .gap = 4}, Flow::Grid);
                take(row->set_grid_rows({GridTrack::star()}));
                take(row->set_grid_columns({GridTrack::pixels(72), GridTrack::star(), GridTrack::star(),
                                            GridTrack::star(), GridTrack::star()}));
                label(*row, rows[i], colors.secondary_text, 14, 400,
                      {.width = 72, .vertical_alignment = Alignment::Center});
                for (int j = 0; j < 4; ++j)
                {
                    auto *cell = label(*row, i ? "—" : columns[j],
                                       i == 0   ? colors.secondary_text
                                       : i == 3 ? colors.accent
                                                : colors.text,
                                       14, 400, {.flex = 1, .vertical_alignment = Alignment::Center});
                    if (i)
                    {
                        cells[i - 1][j] = cell;
                        cell->set_scroll_on_overflow(true);
                    }
                }
            }
            summary = label(*details, "", colors.info_text, 14, 500,
                            {
                                .padding = {8, 6}
            });
            summary->set_wrap(true);
            take(summary->set_style({.foreground  = colors.info_text,
                                     .background  = colors.info_surface,
                                     .font_size   = 14,
                                     .font_weight = 500}));
            section("当前声明", "尺寸与边距  ·  dp");
            const char *names[] = {"宽 × 高",     "最小 / 最大", "内距  左上右下", "外距  左上右下",
                                   "间隔 / 权重", "水平 / 垂直", "Grid  从 0 起"};
            for (size_t i = 0; i < declaration.size(); ++i)
            {
                declaration[i] = property(*details, names[i]);
            }
            section("父级与来源", "Alt+P 父级  ·  Alt+B 返回");
            parent  = property(*details, "父节点");
            overlay = property(*details, "浮层根");
            source  = property(*details, "声明位置", true);
            stamp   = property(*details, "采样信息");
        }

        void feedback(str message)
        {
            take(status->set_text(std::move(message)));
            const bool recording = current.input_session || current.frame_session;
            const bool locked    = source_request.has_value() || tracing || frame_pending || input_pending || recording;
            const auto phase     = task             ? (cancelling    ? "正在取消"
                                                       : tracing     ? "追踪中"
                                                       : interaction ? "拾取中"
                                                                     : "读取中")
                                   : recording      ? "采集中"
                                   : current.client ? "已连接"
                                                    : "未连接";
            take(state->set_text(phase));
            const bool editable = !pinned && !task && !current.client;
            take(application->set_enabled(editable));
            take(endpoint->set_enabled(editable));
            take(connect->set_enabled(editable));
            take(input_button->set_text(docked ? (current.input_session ? "停止采集" : "追踪输入")
                                               : (current.input_session ? "停止采集  F9" : "追踪输入  F9")));
            take(input_button->set_enabled(!task && !current.frame_session && selected()));
            take(frame_button->set_text(docked ? (current.frame_session ? "停止采集" : "分析帧")
                                               : (current.frame_session ? "停止采集  F10" : "分析帧  F10")));
            take(frame_button->set_enabled(!task && !current.input_session && selected()));
            take(trace_button->set_enabled(!task && !recording && selected()));
            if (source_panel)
            {
                source_panel->enable(task.has_value() || recording);
            }
            take(tree->set_enabled(!locked));
            take(up->set_enabled(!locked && selected() && StudioLayout::find(*current.tree, selected()->parent)));
            take(back->set_enabled(!locked && !history.empty()));
            take(pick->set_enabled(!task && !recording && current.tree.has_value()));
            take(refresh->set_enabled(!task && !recording && current.client));
            take(disconnect->set_enabled(!cancelling && (task || current.client || pinned)));
            take(disconnect->set_text(task ? "取消" : "断开"));
            take(windows->set_enabled(!task && !recording && !current.windows.empty()));
            if (verbose)
            {
                std::cout << phase << "  " << status->text() << std::endl;
            }
        }

        const InspectionNode *selected() const
        {
            auto id = tree->selected_node();
            return current.tree && id && current.tree->scene == id->high ? StudioLayout::find(*current.tree, id->low)
                                                                         : nullptr;
        }

        void describe(const InspectionNode *node)
        {
            if (source_panel)
            {
                source_panel->reset(node);
            }
            current.frames.reset();
            current.input.reset();
            frame_panel->hide();
            trace_panel->hide();
            take(frame_button->set_enabled(node && !task && !current.input_session));
            take(input_button->set_enabled(node && !task && !current.frame_session));
            take(trace_button->set_enabled(node && !task && !current.input_session && !current.frame_session));
            take(title->set_text(node ? StudioLayout::identity(*node) : "布局检查"));
            take(hint->set_visibility(node ? Visibility::Collapsed : Visibility::Visible));
            take(details->set_visibility(node ? Visibility::Visible : Visibility::Collapsed));
            take(up->set_enabled(node && node->parent && StudioLayout::find(*current.tree, node->parent)));
            take(back->set_enabled(!history.empty()));
            if (!node)
            {
                return;
            }
            const auto &sample = *current.tree;
            const auto  geo    = StudioLayout::geometry(*node);
            take(summary->set_text(geo.summary));
            auto rectangle = [&](int row, Rect r)
            {
                int col = 0;
                for (auto v : {r.x, r.y, r.width, r.height})
                {
                    take(cells[row][col++]->set_text(node->has_layout ? std::format("{}", v) : "—"));
                }
            };
            rectangle(0, node->bounds);
            rectangle(1, node->clip);
            rectangle(2, geo.intersection.value_or(Rect {}));
            auto values = StudioLayout::declaration(node->layout);
            for (size_t i = 0; i < values.size(); ++i)
            {
                take(declaration[i]->set_text(std::move(values[i])));
            }
            take(parent->set_text(StudioLayout::parent_label(sample, *node)));
            take(overlay->set_text(!node->overlay ? "未知" : *node->overlay ? "是" : "否"));
            const auto &where  = node->source;
            str         origin = where.file.empty() ? "未知" : where.file;
            if (!where.file.empty() && where.line)
            {
                origin += std::format(":{}:{}", where.line, where.column);
            }
            for (const auto &binding : node->bindings)
            {
                origin += std::format("\n{}   {}:{}   求值 {} 次", binding.property, binding.source.line,
                                      binding.source.column, binding.state.evaluations);
                if (binding.last_error)
                {
                    origin += "   绑定错误 " + std::to_string(unsigned(*binding.last_error));
                }
                if (binding.edit_blocked)
                {
                    origin += "   保留草稿";
                }
                if (verbose)
                {
                    std::cout << "binding=" << binding.property << " at=" << binding.source.line << ":"
                              << binding.source.column << " evaluations=" << binding.state.evaluations
                              << " error=" << binding.last_error.has_value() << std::endl;
                }
            }
            take(source->set_text(std::move(origin)));
            take(stamp->set_text(
                std::format("场景 {}    快照 {}    提交帧 {}", sample.scene, sample.sequence, sample.submitted)));
            if (verbose)
            {
                std::cout << "node=" << node->id << " parent=" << node->parent << " sample=" << sample.sequence
                          << " back=" << history.size() << " " << geo.summary << " frame=" << sample.submitted
                          << std::endl;
            }
        }

        // TreeView materializes children asynchronously, including rows outside the viewport.
        void locate(const InspectionNode *node)
        {
            reveal.clear();
            pending_rank.reset();
            take(tree->set_selected_node(node ? std::optional(TreeNodeId {current.tree->scene, node->id})
                                              : std::nullopt));
            describe(node);
            if (!node)
            {
                return;
            }
            details->set_scroll({});
            const auto &sample = *current.tree;
            const auto &nodes  = sample.nodes;
            bool        expand =
                (!node->parent || node == nodes.data()) && std::ranges::any_of(nodes,
                                                                               [&](const auto &n)
                                                                               {
                                                                                   return n.parent == node->id;
                                                                               });
            while (node)
            {
                // Inspection nodes are in depth-first order. Ancestors precede the current row.
                const auto ancestor = std::find_if(nodes.data(), node,
                                                   [&](const auto &row)
                                                   {
                                                       return row.id == node->parent;
                                                   });
                Step       step {
                    .id     = {sample.scene, node->id},
                    .expand = expand
                };
                if (ancestor != node)
                {
                    step.parent = TreeNodeId {sample.scene, ancestor->id};
                }
                step.index = std::count_if(nodes.data(), node,
                                           [&](const auto &row)
                                           {
                                               return row.parent == node->parent;
                                           });
                reveal.push_front(step);
                node   = ancestor == node ? nullptr : ancestor;
                expand = true;
            }
        }

        void reveal_selection()
        {
            while (!reveal.empty())
            {
                const auto &step = reveal.front();
                Status      result;
                if (auto rank = tree->node_rank(step.id))
                {
                    if (step.expand)
                    {
                        result = tree->expand(step.id);
                    }
                    if (result && reveal.size() == 1)
                    {
                        result = tree->scroll_to(*rank > 2 ? *rank - 2 : 0);
                    }
                    reveal.pop_front();
                    pending_rank.reset();
                }
                else
                {
                    auto child = tree->child_rank(step.parent, step.index);
                    if (child && child != pending_rank)
                    {
                        pending_rank = child;
                        result       = tree->scroll_to(*child);
                    }
                    if (result)
                    {
                        break;
                    }
                }
                if (!result)
                {
                    reveal.clear();
                    feedback("无法在树中定位，请刷新后重试。");
                }
            }
        }

        void navigate(bool returning)
        {
            auto *node = selected();
            if (tracing || frame_pending || input_pending || current.input_session || current.frame_session || !node ||
                (returning && history.empty()))
            {
                return;
            }
            auto *next = StudioLayout::find(*current.tree, returning ? history.back() : node->parent);
            if (!next)
            {
                return;
            }
            if (returning)
            {
                history.pop_back();
            }
            else
            {
                history.push_back(node->id);
            }
            locate(next);
            if (!(returning ? back : up)->enabled())
            {
                host_window.focus(tree->id());
            }
        }

        void clear()
        {
            history.clear();
            locate(nullptr);
            take(tree->set_source({}));
            current = {};
            subtree = {};
            take(windows->set_selection({}));
            take(windows->set_options({}));
            take(empty->set_visibility(Visibility::Visible));
            take(empty->set_text("连接目标应用后，在这里浏览控件层次。"));
        }

        void show_frame(size_t index)
        {
            if (!current.frames || task)
            {
                return;
            }
            auto *input = current.input ? &*current.input : nullptr;
            frame_panel->show(*current.frames, *current.tree, index, input);
            if (verbose)
            {
                const auto report = StudioLayout::frame_report(*current.frames, *current.tree, index, input);
                std::cout << report.title << " " << report.summary << "\n"
                          << report.metrics << "\n"
                          << report.steps << std::endl;
            }
        }

        void show_input(InputTraceSnapshot sample)
        {
            trace_panel->input(std::move(sample), *current.tree, selected()->id);
            details->set_scroll({});
            host_window.focus(details->id());
            feedback("已停止输入采集。按 F5 返回最新快照。");
        }

        void show_trace(const LayoutTrace &result)
        {
            auto summary_text = StudioLayout::trace_summary(result);
            if (result.state != LayoutTraceState::Accepted)
            {
                trace_panel->message("布局追踪", summary_text);
                feedback(summary_text);
                return;
            }
            auto heading = std::format("布局追踪  #{}  ·  帧 {}  ·  {} 步{}", result.node, result.submitted,
                                       result.steps.size(), result.truncated ? "  ·  已截断" : "");
            str  metrics = "本帧没有文字排版数据";
            if (result.runs.size() == 1)
            {
                const auto &r = result.runs.front();
                metrics       = std::format("可用 {:g} dp    文字 {:g} dp    字形裁剪 {}", r.available, r.width,
                                            r.clipped ? "是" : "否");
            }
            else if (!result.runs.empty())
            {
                metrics =
                    std::format("采集 {} 段文字{}", result.runs.size(), result.runs_truncated ? " · 后续已截断" : "");
            }
            const auto geometry = StudioLayout::trace_geometry(result);
            trace_panel->layout(result, *current.tree);
            details->set_scroll({});
            host_window.focus(details->id());
            if (verbose)
            {
                std::cout << "trace=" << result.request << " node=" << result.node << " frame=" << result.submitted
                          << " " << metrics << " " << summary_text << " " << geometry << "\n"
                          << StudioLayout::trace_steps(result) << std::endl;
            }
            feedback(heading + "。按 F5 返回最新快照。");
        }

        void finished()
        {
            auto result = task->take_result();
            task.reset();
            completion.disconnect();
            const bool cancelled =
                std::exchange(cancelling, false) || (!result && result.error().kind == ErrorKind::Cancelled);
            const bool was_tracing = std::exchange(tracing, false);
            const bool was_picking = interaction.has_value() && !was_tracing;
            interaction.reset();
            if (auto request = std::exchange(source_request, std::nullopt); request && result && !cancelled)
            {
                if (auto *node = selected())
                {
                    if (workbench)
                    {
                        feedback(workbench->locate(*result->tree, *current.tree, *node));
                    }
                    else
                    {
                        source_panel->accept(*result->tree, *current.tree, *node, *request);
                    }
                }
                else
                {
                    feedback("选择已失效，请重新定位。");
                }
                return;
            }
            if (std::exchange(frame_pending, false) && !cancelled)
            {
                current.frame_session = result ? result->frame_session : 0;
                if (result)
                {
                    current.frame_input_session = result->frame_input_session;
                    current.input               = std::move(result->input);
                    current.frames              = std::move(result->frames);
                    if (current.frames)
                    {
                        const auto peak = frame_panel->load(*current.frames, current.input ? &*current.input : nullptr);
                        details->set_scroll({});
                        show_frame(peak);
                        host_window.focus(details->id());
                        if (!frame_report_path.empty() &&
                            !StudioLayout::export_frames(frame_report_path, *current.frames,
                                                         current.input ? &*current.input : nullptr))
                        {
                            feedback("帧报告写入失败，请检查输出路径。");
                        }
                        else
                        {
                            feedback(current.frames->frames.size() > 1
                                         ? "已停止帧采集。Alt+左 / 右切换帧，按 F5 刷新快照。"
                                         : "已停止帧采集。按 F5 刷新快照。");
                        }
                    }
                    else
                    {
                        feedback(current.frame_input_session
                                     ? "正在采集目标窗口的提交帧与输入交付，保留最近 120 帧。按 F10 停止。"
                                     : "正在采集目标窗口的提交帧，输入追踪不可用。按 F10 停止。");
                    }
                    return;
                }
                if (result.error().kind == ErrorKind::Conflict)
                {
                    feedback("帧采集会话冲突，未停止其他采集。");
                    return;
                }
            }
            if (std::exchange(input_pending, false) && !cancelled)
            {
                current.input_session = result ? result->input_session : 0;
                current.highlighted   = result && result->highlighted;
                if (result)
                {
                    if (result->input)
                    {
                        show_input(std::move(*result->input));
                    }
                    else
                    {
                        trace_panel->message("输入追踪", "正在采集目标窗口输入  ·  按 F9 停止");
                        feedback(current.highlighted
                                     ? "正在记录目标窗口输入。蓝色为裁剪范围，橙色为超出边界。按 F9 停止。"
                                     : "正在记录目标窗口输入。未启用描边，按 F9 停止。");
                    }
                    return;
                }
                if (result.error().kind == ErrorKind::Conflict)
                {
                    feedback("输入采集会话冲突或已被替换，未停止其他采集。");
                    return;
                }
            }
            if (was_tracing)
            {
                trace_panel->hide();
                if (cancelled || (result && !result->trace))
                {
                    trace_panel->message("布局追踪", "已取消追踪，保留原快照。");
                    feedback("已取消追踪，保留原快照。");
                    return;
                }
                if (result)
                {
                    if (selected() && selected()->id == result->trace->node)
                    {
                        show_trace(*result->trace);
                    }
                    else
                    {
                        feedback("选择已变化，已丢弃追踪结果。");
                    }
                    return;
                }
                if (result.error().kind == ErrorKind::PermissionDenied || result.error().kind == ErrorKind::Unsupported)
                {
                    feedback("目标未开放布局追踪，仍可浏览快照。");
                    return;
                }
                if (result.error().kind == ErrorKind::Conflict)
                {
                    feedback("目标已有追踪请求，稍后再试。");
                    return;
                }
            }
            if (was_picking && !result && result.error().kind == ErrorKind::PermissionDenied)
            {
                feedback("目标未授权拾取，请从控件树选择。");
                return;
            }
            if (was_picking && result && (!result->picked || cancelled))
            {
                feedback("已取消拾取，保留原快照。");
                return;
            }
            if (cancelled || !result)
            {
                const bool connected = bool(current.client);
                clear();
                if (!cancelled && verbose)
                {
                    std::cerr << result.error().describe() << '\n';
                }
                if (pinned)
                {
                    feedback(cancelled ? "请求已取消，请在工作台结束并重新启动候选。"
                                       : "检查连接已断开，请在工作台结束并重新启动候选。");
                    return;
                }
                if (!cancelled && result.error().kind == ErrorKind::Stale)
                {
                    feedback("目标窗口或子树已变化，已断开连接。");
                    return;
                }
                if (!cancelled && result.error().kind == ErrorKind::ResourceExhausted)
                {
                    feedback("请求超出端点资源上限，已断开连接。");
                    return;
                }
                if (!cancelled && was_picking && result.error().kind == ErrorKind::TimedOut)
                {
                    feedback("拾取超时，已断开连接。");
                    return;
                }
                feedback(cancelled   ? "已取消，可以重新连接。"
                         : connected ? "读取失败，连接已断开。请确认目标仍在运行后重新连接。"
                                     : "连接失败。请检查应用 ID、端点名称和目标应用的调试设置。");
                return;
            }
            const bool initial     = !current.client || (pinned && !current.tree);
            const bool same_window = current.client == result->client && current.tree && result->tree &&
                                     current.tree->window == result->tree->window;
            const bool same_scene  = same_window && current.tree->scene == result->tree->scene;
            const auto previous    = tree->selected_node();
            const auto wanted      = was_picking ? result->picked : same_scene ? previous : std::nullopt;
            history.clear();
            locate(nullptr);
            current = std::move(*result);
            LookupSpec choices;
            for (auto window : current.windows)
            {
                auto id = std::to_string(u64(window));
                choices.entries.push_back({id, u64(window), "窗口  " + id});
            }
            take(windows->set_selection({}));
            take(windows->set_options(std::move(choices)));

            if (!current.tree)
            {
                take(tree->set_source({}));
                take(empty->set_text("没有可检查的窗口。"));
                take(empty->set_visibility(Visibility::Visible));
                feedback(was_picking ? "拾取目标所在窗口已关闭，当前没有活动窗口。" : "目标没有活动窗口，稍后可刷新。");
                return;
            }
            const auto &sample = *current.tree;
            take(windows->set_selection({
                {std::to_string(u64(sample.window)), u64(sample.window)}
            }));
            take(tree->set_source(sample.source));
            take(empty->set_visibility(sample.nodes.empty() ? Visibility::Visible : Visibility::Collapsed));
            take(empty->set_text(sample.truncated ? "样本已截断，未返回控件。" : "当前窗口没有控件。"));
            const InspectionNode *node    = nullptr;
            auto                  failure = std::exchange(failure_target, std::nullopt);
            if (failure)
            {
                if (failure->window == sample.window && failure->scene == sample.scene && !sample.truncated)
                {
                    node = StudioLayout::find(sample, failure->node);
                }
            }
            else if (wanted && wanted->high == sample.scene && (!was_picking || same_window))
            {
                node = StudioLayout::find(sample, wanted->low);
            }
            else if (initial && !sample.nodes.empty())
            {
                node = &sample.nodes.front();
            }
            if (node)
            {
                locate(node);
            }
            else if (!sample.nodes.empty())
            {
                const auto &root = sample.nodes.front();
                if (std::ranges::any_of(sample.nodes,
                                        [&](const auto &row)
                                        {
                                            return row.parent == root.id;
                                        }))
                {
                    reveal.push_back({
                        {sample.scene, root.id},
                        {},
                        0,
                        true
                    });
                }
            }
            str notice;
            if (failure)
            {
                if (node)
                {
                    feedback("已选择失败节点    " + node->name);
                    load(sample.window, Action::Locate);
                }
                else
                {
                    feedback(sample.truncated ? "样本不完整，无法核对失败节点" : "失败节点已失效，保留回归记录");
                }
                return;
            }
            if (was_picking && !node)
            {
                notice = "拾取目标不在当前样本中，请从树中选择。";
            }
            else if (!node && previous && same_window)
            {
                notice = "原选择已失效，请重新选择。";
            }
            feedback("已读取 " + std::to_string(current.windows.size()) +
                     (subtree.root.low || current.focused_root.low ? " 个窗口，当前子树 " : " 个窗口，当前窗口 ") +
                     std::to_string(sample.nodes.size()) + " 个节点" +
                     (sample.truncated ? "。已达到采样上限，仅显示部分控件。" : "。") + notice);
        }

        enum class Action
        {
            Read,
            Pick,
            Locate,
            Publish,
            Input,
            Frame,
            Trace
        };

        void load(WindowId window = {}, Action action = Action::Read)
        {
            if (pinned && !current.client)
            {
                return;
            }
            if (task || (current.input_session && action != Action::Input) ||
                (current.frame_session && action != Action::Frame))
            {
                return;
            }
            if (application->buffer().text().empty() || endpoint->buffer().text().empty())
            {
                feedback("请输入应用 ID 和端点名称。");
                return;
            }
            if (window == WindowId {} && current.tree)
            {
                window = current.tree->window;
            }
            if (window != subtree.window)
            {
                subtree = {};
            }
            const bool source_action = action == Action::Locate || action == Action::Publish;
            const bool frames        = action == Action::Frame;
            const bool input         = action == Action::Input;
            const auto target = input || frames || action == Action::Trace ? tree->selected_node() : std::nullopt;
            if ((input || frames || action == Action::Trace) && (!selected() || !target))
            {
                feedback("请先在树中选择要追踪的控件。");
                return;
            }
            const auto               sequence = target ? current.tree->sequence : 0;
            std::optional<StopToken> token;
            if (action == Action::Pick || action == Action::Trace)
            {
                token = interaction.emplace().get_token();
            }
            auto work = scope->submit(
                [client = current.client, id = str(application->buffer().text()), name = str(endpoint->buffer().text()),
                 root = subtree, window, token, target, sequence, input, session = current.input_session,
                 failure = failure_target, project = bool(workbench), focused = current.focused_root,
                 highlighted = current.highlighted, frames, source_action, frame_session = current.frame_session,
                 frame_input_session = current.frame_input_session](TaskContext &ctx) -> Result<Sample>
                {
                    if (source_action)
                    {
                        auto live =
                            client->inspect_subtree(window, focused, SteadyClock::now() + 3s, ctx.stop.stop_token());
                        if (!live)
                        {
                            return std::unexpected(live.error());
                        }
                        return Sample {.tree = std::move(*live)};
                    }
                    if (frames)
                    {
                        const auto deadline = SteadyClock::now() + 3s;
                        if (!frame_session)
                        {
                            auto inputs =
                                client->start_input_trace(window, target->high, deadline, ctx.stop.stop_token());
                            auto started =
                                client->start_frame_trace(window, target->high, deadline, ctx.stop.stop_token());
                            if (!started)
                            {
                                if (inputs)
                                {
                                    (void)client->stop_input_trace(window, target->high, *inputs,
                                                                   SteadyClock::now() + 3s);
                                }
                                return std::unexpected(started.error());
                            }
                            return Sample {.frame_session = *started, .frame_input_session = inputs.value_or(0)};
                        }
                        auto   sample = client->stop_frame_trace(window, target->high, frame_session, deadline,
                                                                 ctx.stop.stop_token());
                        Sample report;
                        if (frame_input_session)
                        {
                            auto inputs = client->stop_input_trace(window, target->high, frame_input_session,
                                                                   SteadyClock::now() + 3s, ctx.stop.stop_token());
                            if (inputs)
                            {
                                report.input = std::move(*inputs);
                            }
                        }
                        if (!sample)
                        {
                            return std::unexpected(sample.error());
                        }
                        report.frames = std::move(*sample);
                        return report;
                    }
                    if (input)
                    {
                        return capture_input(*client, window, *target, session, highlighted, ctx.stop.stop_token());
                    }
                    if (target)
                    {
                        auto captured = client->trace_layout(window, *target, sequence, 10s, *token);
                        if (!captured)
                        {
                            return std::unexpected(captured.error());
                        }
                        return Sample {.trace = std::move(*captured)};
                    }
                    return read_target(client, id, name, window, root, ctx.stop.stop_token(), token, failure, project);
                });
            if (!work)
            {
                interaction.reset();
                feedback("无法启动读取任务，请重试。");
                return;
            }
            task          = std::move(*work);
            auto callback = task->connect_completion(app.runtime().main_executor()->post_target(),
                                                     {.run =
                                                          [this]
                                                      {
                                                          finished();
                                                      },
                                                      .reject = [](Error) {}});
            if (!callback)
            {
                if (interaction)
                {
                    interaction->request_stop();
                }
                interaction.reset();
                task->request_cancel();
                task.reset();
                clear();
                feedback("读取任务无法交付，请重新连接。");
                return;
            }
            completion = std::move(*callback);
            if (source_action)
            {
                source_request = action == Action::Publish;
                feedback("正在核对运行时实例与源码版本…");
                return;
            }
            current.frames.reset();
            current.input.reset();
            frame_panel->hide();
            trace_panel->hide();
            if (frames)
            {
                frame_pending = true;
                feedback(current.frame_session ? "正在读取帧记录…" : "正在启动帧采集…");
                return;
            }
            if (input)
            {
                input_pending = true;
                feedback(current.input_session ? "正在停止并读取输入记录…" : "正在启动输入采集…");
                return;
            }
            tracing = target.has_value();
            if (tracing)
            {
                trace_panel->message("布局追踪", "等待下一次布局  ·  再按 F8 取消");
                feedback("等待下一次布局，请在 10 秒内调整目标窗口大小或滚动内容。再按 F8 或点击取消。");
                return;
            }
            feedback(action == Action::Pick ? "请在目标窗口点击控件，按 Esc 或点击取消退出拾取。"
                                            : "正在读取目标窗口和控件树…");
        }

    public:
        nlohmann::json assistant_sample() const
        {
            if (!pinned || !current.tree)
            {
                return nullptr;
            }
            const auto    &sample = *current.tree;
            nlohmann::json result = {
                {"source",         "runtime:inspector"   },
                {"scene",          sample.scene          },
                {"sequence",       sample.sequence       },
                {"submitted",      sample.submitted      },
                {"window",         u64(sample.window)    },
                {"windowCount",    current.windows.size()},
                {"nodeCount",      sample.nodes.size()   },
                {"truncated",      sample.truncated      },
                {"refreshPending", bool(task)            }
            };
            auto chosen = selected();
            for (const auto &node : sample.nodes)
            {
                if (&node != chosen && (node.name.empty() || result["controls"].size() >= 80))
                {
                    continue;
                }
                nlohmann::json item = {
                    {"id",      node.id                                                              },
                    {"parent",  node.parent                                                          },
                    {"control", StudioLayout::identity(node)                                         },
                    {"layout",  StudioLayout::geometry(node).summary                                 },
                    {"bounds",  {node.bounds.x, node.bounds.y, node.bounds.width, node.bounds.height}},
                    {"clip",    {node.clip.x, node.clip.y, node.clip.width, node.clip.height}        },
                    {"file",    Path {node.source.file}.filename()                                   },
                    {"line",    node.source.line                                                     }
                };
                for (const auto &binding : node.bindings)
                {
                    item["bindings"].push_back({
                        {"property",    binding.property              },
                        {"line",        binding.source.line           },
                        {"evaluations", binding.state.evaluations     },
                        {"error",       binding.last_error.has_value()},
                        {"draft",       binding.edit_blocked          }
                    });
                }
                if (&node == chosen)
                {
                    result["selected"] = item;
                }
                result["controls"].push_back(std::move(item));
            }
            return result;
        }

        void bind_candidate(str id, str name, std::shared_ptr<InspectionClient> client,
                            std::optional<AutomationNode> failure)
        {
            completion.disconnect();
            if (interaction)
            {
                interaction->request_stop();
            }
            if (task)
            {
                task->request_cancel();
            }
            task.reset();
            interaction.reset();
            source_request.reset();
            cancelling = tracing = input_pending = frame_pending = false;
            clear();
            pinned                     = bool(client);
            workbench->inspector_focus = pinned ? static_cast<Control *>(tree) : application;
            take(application->set_text(std::move(id)));
            take(endpoint->set_text(std::move(name)));
            current.client = std::move(client);
            failure_target = failure;
            feedback(pinned ? "已连接构建候选" : "候选检查已结束");
            if (pinned)
            {
                load(failure ? failure->window : WindowId {});
            }
        }

        Studio(Application &host, Window &view, StudioProject::Workbench *documents, str id, str name, bool log,
               bool light, Subtree root_sample, std::filesystem::path directory, DockItem *pane = nullptr)
            : app(host), host_window(view), workbench(documents), colors(fluent_palette(!light)), subtree(root_sample),
              scope(take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 1}))),
              project(std::move(directory)), verbose(log)
        {
            if (!pane)
            {
                take(host_window.set_theme(
                    {.foreground = colors.text, .border = colors.border, .accent = colors.accent, .font_size = 15}));
            }
            if (!pane)
            {
                take(host_window.set_background(colors.canvas));
            }
            auto root = std::make_unique<Container>(Flow::Grid);
            take(root->set_grid_columns({GridTrack::star()}));
            take(root->set_grid_rows(
                {GridTrack::automatic(), GridTrack::automatic(), GridTrack::star(), GridTrack::pixels(20)}));
            take(root->set_layout({
                .padding = {22, 18},
                .gap     = 16
            }));
            auto *header = add<Container>(*root, {.height = 34, .gap = 10}, Flow::Row);
            if (!pane)
            {
                label(*header, "Simple Studio", colors.text, 23, 700, {.vertical_alignment = Alignment::Center});
            }
            label(*header, "控件检查器", colors.accent, 16, 500, {.flex = 1, .vertical_alignment = Alignment::Center});
            frame_button = add<Button>(*header,
                                       {
                                           .width   = 140,
                                           .height  = 34,
                                           .padding = {10, 4}
            },
                                       pane ? "分析帧" : "分析帧  F10");
            take(apply_fluent_button(*frame_button, colors, false));
            take(links.add(frame_button->clicked.connect(
                [this]
                {
                    load({}, Action::Frame);
                })));
            input_button = add<Button>(*header,
                                       {
                                           .width   = 138,
                                           .height  = 34,
                                           .padding = {10, 4}
            },
                                       pane ? "追踪输入" : "追踪输入  F9");
            take(apply_fluent_button(*input_button, colors, false));
            take(links.add(input_button->clicked.connect(
                [this]
                {
                    load({}, Action::Input);
                })));
            trace_button = add<Button>(*header,
                                       {
                                           .width   = 140,
                                           .height  = 34,
                                           .padding = {10, 4}
            },
                                       pane ? "追踪布局" : "追踪布局  F8");
            take(apply_fluent_button(*trace_button, colors, false));
            take(links.add(trace_button->clicked.connect(
                [this]
                {
                    load({}, Action::Trace);
                })));
            label(*header, project.empty() ? "只读" : "项目", colors.secondary_text, 14, 400,
                  {.vertical_alignment = Alignment::Center});
            state = label(*header, "", colors.accent, 15, 500, {.vertical_alignment = Alignment::Center});

            auto *bar     = add<Container>(*root, {.gap = 10}, Flow::Row);
            application   = field(*bar, "应用 ID", std::move(id), 2);
            endpoint      = field(*bar, "端点名称", std::move(name), 1);
            pick          = button(*bar, "拾取", false,
                                   [this]
                                   {
                              load({}, Action::Pick);
                                   });
            connect       = button(*bar, "连接", true,
                                   [this]
                                   {
                                 load();
                                   });
            disconnect    = button(*bar, "断开", false,
                                   [this]
                                   {
                                    if (task)
                                    {
                                        cancelling = true;
                                        if (interaction)
                                        {
                                            interaction->request_stop();
                                        }
                                        else
                                        {
                                            task->request_cancel();
                                        }
                                        feedback("正在取消请求…");
                                    }
                                    else if (pinned)
                                    {
                                        bind_candidate("", "native-gui", {}, {});
                                    }
                                    else
                                    {
                                        clear();
                                        feedback("已断开连接。");
                                    }
                                   });
            auto *content = add<Container>(*root, {.gap = 14}, Flow::Grid);
            take(content->set_grid_columns({GridTrack::star(), pane ? GridTrack::star(1.2f) : GridTrack::pixels(470)}));
            take(content->set_grid_rows({GridTrack::star()}));
            auto *left = add<Container>(*content, {.padding = 16, .gap = 12, .flex = 1});
            take(left->set_style({.background = colors.surface}));
            auto *tools = add<Container>(*left, {.height = 40, .gap = 10}, Flow::Row);
            label(*tools, "控件树", colors.text, 18, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
            windows = add<ComboBox>(*tools, {.width = 116, .height = 40, .padding = 8});
            windows->set_semantics("目标窗口", Role::List);
            take(windows->set_style({.background = colors.canvas, .border = colors.border, .border_width = 1}));
            take(links.add(windows->selection_changed.connect(
                [this](const std::vector<ChoiceValue> &selection)
                {
                    if (!selection.empty())
                    {
                        load(static_cast<WindowId>(std::get<u64>(selection.front().value)));
                    }
                })));
            refresh = button(*tools, "刷新", false,
                             [this]
                             {
                                 load();
                             });
            empty   = label(*left, "连接目标应用后，在这里浏览控件层次。", colors.secondary_text, 15, 400,
                            {
                                .margin = {0, 12}
            });
            tree    = add<TreeView>(*left, {.flex = 1});
            tree->set_semantics("控件树", Role::Group);
            take(tree->set_text_field(1));
            take(tree->set_row_height(36));
            take(tree->set_style({.background = colors.surface}));
            take(tree->set_row_colors({.hover = colors.hover, .selection = colors.info_surface}));
            take(links.add(tree->changed.connect(
                [this](const TreeNodeId &id)
                {
                    if (!current.tree || current.tree->scene != id.high)
                    {
                        return;
                    }
                    history.clear();
                    reveal.clear();
                    details->set_scroll({});
                    describe(StudioLayout::find(*current.tree, id.low));
                })));
            take(links.add(app.updating.connect(
                [this]
                {
                    reveal_selection();
                })));
            build_details(*content);
            status = label(*root, "", colors.secondary_text, 14);
            status->set_scroll_on_overflow(true);
            if (pane)
            {
                docked                     = true;
                workbench->inspector_focus = application;
                auto layout                = root->layout();
                layout.flex                = 1;
                layout.min_width           = 700;
                layout.min_height          = 380;
                layout.padding             = 8;
                layout.gap                 = 8;
                take(root->set_layout(layout));
                for (auto button : {frame_button, input_button, trace_button})
                {
                    auto size  = button->layout();
                    size.width = 88;
                    take(button->set_layout(size));
                }
                auto *scroll = add<ScrollView>(*pane, {});
                for (auto *button : {pick, connect, disconnect})
                {
                    auto size    = button->layout();
                    size.width   = 70;
                    size.padding = {16, 7};
                    take(button->set_layout(size));
                }
                auto *surface = root.get();
                scroll->append(std::move(root));
                take(links.add(app.updating.connect(
                    [scroll, surface]
                    {
                        auto       size   = scroll->scroll_viewport();
                        auto       layout = surface->layout();
                        const auto w = std::max(size.x, layout.min_width), h = std::max(size.y, layout.min_height);
                        if (layout.width != w || layout.height != h)
                        {
                            layout.width  = w;
                            layout.height = h;
                            take(surface->set_layout(layout));
                        }
                    })));
                describe(nullptr);
                feedback("输入目标应用 ID 后连接，选择控件可查看布局和追踪数据。");
                return;
            }
            host_window.set_root(std::move(root));
            if (verbose)
            {
                take(links.add(host_window.presented.connect(
                    [this](const FrameStatistics &frame)
                    {
                        if (current.frame_session && !task)
                        {
                            std::cout << "frame session=" << current.frame_session << " frame=" << frame.submitted
                                      << std::endl;
                        }
                        if (current.input_session && !task)
                        {
                            std::cout << "input session=" << current.input_session << " frame=" << frame.submitted
                                      << std::endl;
                        }
                    })));
            }
            take(links.add(host_window.register_shortcut(take(KeyGesture::parse("Ctrl+Q")),
                                                         [this]
                                                         {
                                                             app.request_close();
                                                         })));
            take(links.add(host_window.register_shortcut(take(KeyGesture::parse("F5")),
                                                         [this]
                                                         {
                                                             if (current.client)
                                                             {
                                                                 load();
                                                             }
                                                         })));
            auto shortcut = [&](str key, auto action)
            {
                take(links.add(host_window.register_shortcut(take(KeyGesture::parse(key)), std::move(action))));
            };
            shortcut("F10",
                     [this]
                     {
                         load({}, Action::Frame);
                     });
            shortcut("Alt+Left",
                     [this]
                     {
                         if (current.frames)
                         {
                             frame_panel->step(-1);
                         }
                         else
                         {
                             trace_panel->step(-1);
                         }
                     });
            shortcut("Alt+Right",
                     [this]
                     {
                         if (current.frames)
                         {
                             frame_panel->step(1);
                         }
                         else
                         {
                             trace_panel->step(1);
                         }
                     });
            shortcut("F9",
                     [this]
                     {
                         load({}, Action::Input);
                     });
            shortcut("F8",
                     [this]
                     {
                         if (tracing && interaction)
                         {
                             cancelling = true;
                             interaction->request_stop();
                             feedback("正在取消追踪…");
                         }
                         else
                         {
                             load({}, Action::Trace);
                         }
                     });
            shortcut("F6",
                     [this]
                     {
                         if (tree->focused() && selected())
                         {
                             host_window.focus(details->id());
                         }
                         else
                         {
                             host_window.focus(tree->id());
                         }
                         if (verbose)
                         {
                             std::cout << "focus=" << (details->focused() ? "layout" : "tree") << std::endl;
                         }
                     });
            shortcut("Alt+B",
                     [this]
                     {
                         navigate(true);
                     });
            shortcut("Alt+P",
                     [this]
                     {
                         navigate(false);
                     });
            describe(nullptr);
            feedback("输入已启用调试端点的应用 ID，然后连接。");
            if (!application->buffer().text().empty())
            {
                load(subtree.window);
            }
        }

        ~Studio()
        {
            links.disconnect_all();
            completion.disconnect();
            if (interaction)
            {
                interaction->request_stop();
            }
            scope->request_stop();
        }
    };
} // namespace

int main(int argc, char **argv)
try
{
    auto studio_arguments = CommandLineArguments::from_argv(argc, argv);
#ifdef STUDIO_ASSISTANT_CEF
    const int child = CefEngine::execute_process(argc, argv);
    if (child >= 0)
    {
        return child;
    }
#endif
    std::setlocale(LC_CTYPE, "");
    str     application, root, preview, project, entry, preview_host, record, output, baseline, endpoint = "native-gui";
    str     candidate, workspace_path, automation;
    bool    standalone {}, home {};
    bool    help {}, verbose {}, light {}, snapshot_only {}, empty_items {}, auto_preview {};
    Subtree subtree;
    CommandLineParser parser;
    take(parser.add_flag("inspector", standalone, 0, "单独打开控件检查器"));
    take(parser.add_flag("home", home, 0, "打开工作台欢迎页，跳过恢复"));
    take(parser.add_flag("help", help, 'h', "显示帮助"));
    take(parser.add_flag("light", light, 'l', "使用浅色主题"));
    take(parser.add_option("frame-report", frame_report_path, 0, "FILE", "将停止采集的帧会话追加到 JSONL 文件"));
    take(parser.add_option("record", record, 'r', "TEST.py", "连接单窗口应用，录制语义操作并导出 Python 测试"));
    take(parser.add_option("project", project, 'd', "DIR", "启用指定项目目录内的源码定位与单值修改"));
    take(parser.add_option("workspace", workspace_path, 0, "FILE", "创建或重开受信任的工作区，重开时无需项目参数"));
    take(parser.add_option("entry", entry, 'i', "PAGE.gui", "打开多文档项目工作台，路径相对于 --project"));
    take(parser.add_flag("auto-preview", auto_preview, 0, "打开工作台后启动模拟预览"));
    take(parser.add_option("preview-host", preview_host, 0, "EXE", "为 F7 指定受信任的项目预览程序，需配合 --entry"));
    take(parser.add_option("candidate", candidate, 0, "PROFILE", "受信任的 CMake 候选文件，F11 调试，F2 回归"));
    take(parser.add_flag("empty-list", empty_items, 0, "批量预览时将模拟列表置空"));
    take(parser.add_flag("snapshot-only", snapshot_only, 0, "写完快照后自动退出，需配合 --snapshot"));
    take(parser.add_option("snapshot", output, 'o', "DIR", "将预览结果、截图和差异图保存到新目录"));
    take(parser.add_option("baseline", baseline, 'b', "DIR", "将预览与已有快照比较，需配合 --snapshot"));
    take(parser.add_option("preview", preview, 'p', "PLAN.json", "批量预览本地页面并比较尺寸、语言和主题"));
    take(parser.add_option("subtree", root, 's', "WINDOW:SCENE:NODE", "首次连接时只读取指定子树，需指定应用"));
    take(parser.add_flag("verbose", verbose, 'v', "输出检查状态或预览对比结果"));
    take(parser.add_option("application", application, 'a', "ID", "启动时连接指定应用"));
    take(parser.add_option("endpoint", endpoint, 'e', "NAME", "本机端点名称，默认 native-gui"));
    take(parser.add_option("automation", automation, 0, "ID", "为工作台显式开放本机自动化、输入、截图与检查端点"));
    take(parser.parse(studio_arguments));
    if (help)
    {
        std::cout << parser.help("simple-studio", "检查 NativeGui 应用、编辑项目源码或批量预览本地页面。\n");
        return 0;
    }
    if (!parser.positionals().empty() || (!root.empty() && (application.empty() || !subtree.parse(root))))
    {
        return 2;
    }
    StudioProject::Workspace session;
    const bool launch_home = !standalone && application.empty() && project.empty() && entry.empty() &&
                             workspace_path.empty() && preview.empty() && record.empty() && endpoint == "native-gui";
    if ((home && !launch_home) ||
        (standalone && (!entry.empty() || !workspace_path.empty() || !record.empty() || !preview.empty())))
    {
        return 2;
    }
    if (launch_home && !home)
    {
        auto last =
            nlohmann::json::parse(std::ifstream(StudioProject::Workspace::state_dir() / "last.json"), nullptr, false);
        if (last.is_string())
        {
            try
            {
                session.file = std::filesystem::u8path(last.get<str>());
                session.load();
                if (!std::filesystem::is_regular_file(std::filesystem::path(session.project) / session.entry) ||
                    !StudioProject::read(session.project, session.entry))
                {
                    session = {};
                }
                else
                {
                    project      = session.project;
                    entry        = session.entry;
                    candidate    = session.candidate;
                    preview_host = session.host;
                    light |= session.light;
                }
            }
            catch (const std::exception &e)
            {
                std::cerr << e.what() << '\n';
                session = {};
            }
        }
    }
    if (!workspace_path.empty())
    {
        session.file = std::filesystem::absolute(workspace_path);
        if (std::filesystem::exists(session.file))
        {
            if (!project.empty() || !entry.empty() || !preview_host.empty() || !candidate.empty())
            {
                std::cerr << "已有工作区只需传入 --workspace，请勿重复指定项目参数。\n";
                return 2;
            }
            session.load();
            project      = session.project;
            entry        = session.entry;
            preview_host = session.host;
            candidate    = session.candidate;
            light |= session.light;
        }
        else if (entry.empty() || project.empty())
        {
            std::cerr << "新建工作区需要 --project 和 --entry。\n";
            return 2;
        }
    }
    if ((!candidate.empty() && (entry.empty() || !application.empty())) || (!preview_host.empty() && entry.empty()) ||
        (empty_items && preview.empty()) || (snapshot_only && output.empty()) || (!output.empty() && preview.empty()) ||
        (!baseline.empty() && output.empty()))
    {
        return 2;
    }
    if (!entry.empty() || launch_home)
    {
        if ((!launch_home && project.empty()) || !preview.empty() || !record.empty() ||
            (application.empty() && endpoint != "native-gui"))
        {
            std::cerr << "工作台需要 --project 和 --entry，可用 --application 连接目标。\n";
            return 2;
        }
        take(register_gpu_controls());
#ifdef STUDIO_MARKDOWN_VIEW
        take(register_markdown_view());
#endif
        StudioProject::AssistantRuntime *assistant_context {};
#ifdef STUDIO_ASSISTANT_BROWSER
        StudioProject::AssistantRuntime assistant_runtime(argc, argv);
        assistant_context = &assistant_runtime;
#endif
        std::optional<bool> start_page;
        do
        {
            auto directory = project.empty() ? std::filesystem::path {} : std::filesystem::canonical(project);
            ApplicationOptions options;
            options.window.title = "Simple Studio - Project";
            options.window.style =
                Platform::WindowStyle::Bare | Platform::WindowStyle::Resizable | Platform::WindowStyle::CloseButton;
            options.window.width                    = 1080;
            options.window.height                   = 740;
            options.window.size_constraints.minimum = {920, 560};
            options.rendering                       = take(automatic_backend(take(vulkan_backend())));
            const auto font                         = take(resolve_system_font("sans-serif", U"项目源码"));
            options.default_font                    = Platform::Text::FontRegistration {.path       = font.path.to_string(),
                                                                                        .family     = "Studio UI",
                                                                                        .face_index = font.face_index};
            auto app                                = take(Application::create(std::move(options)));
#ifdef _WIN32
            auto rounded = app->window().native_window()->set_corner_preference(Platform::CornerPreference::Round);
            if (!rounded && !rounded.error().is(ErrorKind::Unsupported))
            {
                take(std::move(rounded));
            }
#endif
            {
                session.host      = preview_host;
                session.candidate = candidate;
                StudioProject::Workbench workbench(*app, directory, entry, light, verbose, session, assistant_context);
                workbench.automation_id = automation;
                std::unique_ptr<AutomationEndpoint> driver;
                if (!automation.empty())
                {
                    driver = take(AutomationEndpoint::start(*app, {.application_id           = automation,
                                                                   .allow_input              = true,
                                                                   .allow_read_content       = true,
                                                                   .allow_actions            = true,
                                                                   .allow_edit               = true,
                                                                   .allow_window_management  = true,
                                                                   .allow_screenshots        = true,
                                                                   .allow_inspection_control = true}));
                }
                std::unique_ptr<Studio> embedded;
                workbench.build_inspector = [&]
                {
                    embedded = std::make_unique<Studio>(*app, app->window(), &workbench, "", "native-gui", verbose,
                                                        light, subtree, directory, workbench.inspector_pane);
                    workbench.inspect_snapshot = [&]
                    {
                        return embedded->assistant_sample();
                    };
                };
                if (auto_preview && !entry.empty())
                {
                    workbench.show_preview();
                }
                std::unique_ptr<Studio> inspector;
                Connection              retired;
                workbench.close_inspector = [&]
                {
                    if (embedded)
                    {
                        embedded->bind_candidate("", "native-gui", {}, {});
                    }
                };
                workbench.inspect_run = [&](str app_id, str endpoint_name, std::shared_ptr<InspectionClient> client,
                                            std::optional<AutomationNode> failure)
                {
                    workbench.show_inspector();
                    embedded->bind_candidate(std::move(app_id), std::move(endpoint_name), std::move(client), failure);
                };
                if (!application.empty())
                {
                    WindowOptions view;
                    view.window.title                    = "Simple Studio - Inspector";
                    view.window.width                    = 1060;
                    view.window.height                   = 810;
                    view.window.size_constraints.minimum = {850, 550};
                    auto *window                         = take(app->create_window(std::move(view)));
                    inspector = std::make_unique<Studio>(*app, *window, &workbench, application, endpoint, verbose,
                                                         light, subtree, directory);
                    retired   = take(app->close_finished.connect(
                        [&, id = window->id()](const WindowCloseResult &result)
                        {
                            if (result.result && std::ranges::find(result.windows, id) != result.windows.end())
                            {
                                inspector.reset();
                            }
                        }));
                }
                take(app->run());
                start_page = workbench.start_page;
            }
#ifdef STUDIO_ASSISTANT_BROWSER
            if (!start_page)
            {
                take(assistant_runtime.shutdown());
            }
#endif
            take(app->shutdown());
            if (start_page)
            {
                light = *start_page;
                project.clear();
                entry.clear();
                preview_host.clear();
                candidate.clear();
                application.clear();
                session = {};
            }
        }
        while (start_page);
        return 0;
    }
    if (!record.empty())
    {
        if (application.empty() || !root.empty() || !project.empty() || !preview.empty() ||
            std::filesystem::path(record).extension() != ".py")
        {
            std::cerr << "录制需要 -a 应用 ID 和新建的 .py 文件，不能与其他模式组合。\n";
            return 2;
        }
        return run_recorder(application, endpoint, record, light, verbose);
    }
    if (!preview.empty())
    {
        if (!project.empty() || !application.empty() || endpoint != "native-gui")
        {
            return 2;
        }
        return run_preview(preview, light, verbose, output, baseline, snapshot_only, empty_items);
    }
    if (!project.empty())
    {
        project = std::filesystem::canonical(project).generic_string();
        if (!std::filesystem::is_directory(project))
        {
            return 2;
        }
        take(register_ui_controls());
#ifdef STUDIO_MARKDOWN_VIEW
        take(register_markdown_view());
#endif
    }
    ApplicationOptions options;
    options.window.title                    = "Simple Studio";
    options.window.width                    = 1060;
    options.window.height                   = 810;
    options.window.size_constraints.minimum = {850, 550};
    options.rendering                       = take(software_backend());
    auto app                                = take(Application::create(std::move(options)));
    {
        Studio studio(*app, app->window(), nullptr, std::move(application), std::move(endpoint), verbose, light,
                      subtree, project);
        take(app->run());
    }
    take(app->shutdown());
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
