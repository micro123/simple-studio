#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <libsimple/native_gui/fluent.hpp>
#include <libsimple/native_gui/inspection_client.hpp>
#include <libsimple/native_gui/selection.hpp>
#include <libsimple/native_gui/tree.hpp>
#include <libsimple/runtime/app/command_line.hpp>
#include <algorithm>
#include <clocale>
#include <iostream>

using namespace Simple;
using namespace Simple::NativeGui;
using namespace std::chrono_literals;

namespace
{
    template <class T>
    T take(Result<T> result)
    {
        if (!result)
        {
            throw std::runtime_error(result.error().describe());
        }
        if constexpr (!std::is_void_v<T>)
        {
            return std::move(*result);
        }
    }

    struct Sample
    {
        std::shared_ptr<InspectionClient> client;
        std::vector<WindowId>             windows;
        std::optional<InspectionTree>     tree;
    };

    Result<Sample> read_target(std::shared_ptr<InspectionClient> client, const str &application, const str &endpoint,
                               WindowId preferred, StopToken stop)
    {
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
        Sample result {std::move(client), std::move(*windows), {}};
        if (!result.windows.empty())
        {
            const auto id   = std::ranges::find(result.windows, preferred) == result.windows.end()
                                  ? result.windows.front()
                                  : preferred;
            auto       tree = result.client->inspect(id, deadline, stop);
            if (!tree)
            {
                return std::unexpected(tree.error());
            }
            result.tree = std::move(*tree);
        }
        return result;
    }

    class Studio
    {
        Application                      &app;
        FluentPalette                     colors = fluent_palette(true);
        std::shared_ptr<TaskScope>        scope;
        std::optional<TaskHandle<Sample>> task;
        TaskCompletionConnection          completion;
        ConnectionGroup                   links;
        Sample                            current;
        bool                              cancelling {};
        std::optional<TreeNodeId>         reveal;
        TextBox                          *application {}, *endpoint {};
        Button                           *connect {}, *refresh {}, *disconnect {};
        ComboBox                         *windows {};
        TreeView                         *tree {};
        TextBlock *state {}, *status {}, *count {}, *empty {}, *node_type {}, *node_name {}, *node_id {}, *parent_id {},
            *scene {}, *sequence {};
        bool verbose {};

        template <class T, class... Args>
        T *add(Container &parent, Layout layout, Args &&...args)
        {
            auto  item    = std::make_unique<T>(std::forward<Args>(args)...);
            auto *control = item.get();
            take(control->set_layout(layout));
            parent.append(std::move(item));
            return control;
        }

        TextBlock *label(Container &parent, str value, Color ink, float size = 15, int weight = 400, Layout layout = {})
        {
            auto *text = add<TextBlock>(parent, layout, std::move(value));
            take(text->set_style({.foreground = ink, .font_size = size, .font_weight = weight}));
            text->set_wrap(false);
            return text;
        }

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

        TextBlock *property(Container &panel, str name)
        {
            auto *row = add<Container>(panel, {.height = 29, .gap = 12}, Flow::Row);
            label(*row, std::move(name), colors.secondary_text, 14, 400,
                  {.width = 80, .vertical_alignment = Alignment::Center});
            auto *value = label(*row, "—", colors.text, 15, 400, {.flex = 1, .vertical_alignment = Alignment::Center});
            value->set_scroll_on_overflow(true);
            return value;
        }

        void feedback(str message)
        {
            take(status->set_text(std::move(message)));
            const auto phase = task ? (cancelling ? "正在取消" : "读取中") : current.client ? "已连接" : "未连接";
            take(state->set_text(phase));
            if (verbose)
            {
                std::cout << phase << "  " << status->text() << std::endl;
            }
            const bool editable = !task && !current.client;
            take(application->set_enabled(editable));
            take(endpoint->set_enabled(editable));
            take(connect->set_enabled(editable));
            take(refresh->set_enabled(!task && current.client));
            take(disconnect->set_enabled(!cancelling && (task || current.client)));
            take(disconnect->set_text(task ? "取消" : "断开"));
            take(windows->set_enabled(!task && !current.windows.empty()));
        }

        void select(const InspectionNode *node)
        {
            take(node_type->set_text(node ? (node->type.empty() ? "Control" : node->type) : "—"));
            take(node_name->set_text(node ? (node->name.empty() ? "未命名" : node->name) : "—"));
            take(node_id->set_text(node ? std::to_string(node->id) : "—"));
            take(parent_id->set_text(node ? (node->parent ? std::to_string(node->parent) : "根节点") : "—"));
            if (verbose && node)
            {
                std::cout << "node=" << node->id << " parent=" << node->parent << std::endl;
            }
        }

        void clear()
        {
            reveal.reset();
            take(tree->set_source({}));
            take(tree->set_selected_node({}));
            current = {};
            take(windows->set_selection({}));
            take(windows->set_options({}));
            select(nullptr);
            take(count->set_text(""));
            take(scene->set_text("—"));
            take(sequence->set_text("—"));
            take(empty->set_visibility(Visibility::Visible));
            take(empty->set_text("连接目标应用后，在这里浏览控件层次。"));
        }

        void finished()
        {
            auto result = task->take_result();
            task.reset();
            completion.disconnect();
            const bool cancelled =
                std::exchange(cancelling, false) || (!result && result.error().kind == ErrorKind::Cancelled);
            if (cancelled || !result)
            {
                const bool connected = bool(current.client);
                clear();
                if (!cancelled && verbose)
                {
                    std::cerr << result.error().describe() << '\n';
                }
                feedback(cancelled   ? "已取消，可以重新连接。"
                         : connected ? "读取失败，连接已断开。请确认目标仍在运行后重新连接。"
                                     : "连接失败。请检查应用 ID、端点名称和目标应用的调试设置。");
                return;
            }
            current = std::move(*result);
            LookupSpec choices;
            for (auto window : current.windows)
            {
                auto id = std::to_string(u64(window));
                choices.entries.push_back({id, u64(window), "窗口  " + id});
            }
            take(windows->set_selection({}));
            take(windows->set_options(std::move(choices)));
            select(nullptr);
            reveal.reset();
            if (!current.tree)
            {
                take(tree->set_source({}));
                take(empty->set_text("没有可检查的窗口。"));
                take(empty->set_visibility(Visibility::Visible));
                take(scene->set_text("—"));
                take(sequence->set_text("—"));
                take(count->set_text(""));
                feedback("目标没有活动窗口，稍后可刷新。");
                return;
            }
            const auto &sample = *current.tree;
            take(windows->set_selection({
                {std::to_string(u64(sample.window)), u64(sample.window)}
            }));
            take(tree->set_source(sample.source));
            take(tree->set_selected_node({}));
            take(empty->set_visibility(sample.nodes.empty() ? Visibility::Visible : Visibility::Collapsed));
            take(empty->set_text("当前窗口没有控件。"));
            take(count->set_text(std::to_string(sample.nodes.size()) + " 个节点"));
            take(scene->set_text(std::to_string(sample.scene)));
            take(sequence->set_text(std::to_string(sample.sequence)));
            if (!sample.nodes.empty())
            {
                const auto      &root = sample.nodes.front();
                const TreeNodeId id {sample.scene, root.id};
                take(tree->set_selected_node(id));
                select(&root);
                if (std::ranges::any_of(sample.nodes,
                                        [&](const auto &row)
                                        {
                                            return row.parent == root.id;
                                        }))
                {
                    reveal = id;
                }
            }
            feedback("已读取 " + std::to_string(current.windows.size()) + " 个窗口，当前窗口 " +
                     std::to_string(sample.nodes.size()) + " 个节点" +
                     (sample.truncated ? "。已达到采样上限，仅显示部分控件。" : "。"));
        }

        void load(WindowId window = {})
        {
            if (task)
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
            auto work = scope->submit(
                [client = current.client, id = str(application->buffer().text()), name = str(endpoint->buffer().text()),
                 window](TaskContext &ctx)
                {
                    return read_target(client, id, name, window, ctx.stop.stop_token());
                });
            if (!work)
            {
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
                task->request_cancel();
                task.reset();
                clear();
                feedback("读取任务无法交付，请重新连接。");
                return;
            }
            completion = std::move(*callback);
            feedback("正在读取目标窗口和控件树…");
        }

    public:
        Studio(Application &host, str id, str name, bool log)
            : app(host), scope(take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 1}))),
              verbose(log)
        {
            take(app.window().set_theme(
                {.foreground = colors.text, .border = colors.border, .accent = colors.focus, .font_size = 15}));
            take(app.window().set_background(colors.canvas));
            auto root = std::make_unique<Container>();
            take(root->set_layout({
                .padding = {22, 18},
                .gap     = 16
            }));
            auto *header = add<Container>(*root, {.height = 34, .gap = 16}, Flow::Row);
            label(*header, "Simple Studio", colors.text, 23, 700, {.vertical_alignment = Alignment::Center});
            label(*header, "控件检查器", colors.accent, 16, 500, {.flex = 1, .vertical_alignment = Alignment::Center});
            label(*header, "只读", colors.secondary_text, 14, 400, {.vertical_alignment = Alignment::Center});
            state = label(*header, "", colors.accent, 15, 500, {.vertical_alignment = Alignment::Center});

            auto *bar     = add<Container>(*root, {.gap = 10}, Flow::Row);
            application   = field(*bar, "应用 ID", std::move(id), 2);
            endpoint      = field(*bar, "端点名称", std::move(name), 1);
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
                                        task->request_cancel();
                                        feedback("正在取消请求…");
                                    }
                                    else
                                    {
                                        clear();
                                        feedback("已断开连接。");
                                    }
                                   });
            auto *content = add<Container>(*root, {.gap = 14, .flex = 1}, Flow::Row);
            auto *left    = add<Container>(*content, {.padding = 16, .gap = 12, .flex = 1});
            take(left->set_style({.background = colors.surface}));
            auto *tools = add<Container>(*left, {.height = 40, .gap = 10}, Flow::Row);
            label(*tools, "控件树", colors.text, 18, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
            count   = label(*tools, "", colors.secondary_text, 14, 400, {.vertical_alignment = Alignment::Center});
            windows = add<ComboBox>(*tools, {.width = 144, .height = 40, .padding = 8});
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
                    const auto &nodes = current.tree->nodes;
                    const auto  row   = std::ranges::find(nodes, id.low, &InspectionNode::id);
                    select(row == nodes.end() ? nullptr : &*row);
                })));
            take(links.add(app.updating.connect(
                [this]
                {
                    if (reveal && tree->node_rank(*reveal))
                    {
                        (void)tree->expand(*reveal);
                        reveal.reset();
                    }
                })));
            auto *right = add<Container>(*content, {.width = 300, .padding = 18, .gap = 4});
            take(right->set_style({.background = colors.surface}));
            label(*right, "节点信息", colors.text, 18, 600,
                  {
                      .height = 34,
                      .margin = {0, 0, 0, 8}
            });
            node_type  = property(*right, "控件类型");
            node_name  = property(*right, "声明名称");
            node_id    = property(*right, "节点 ID");
            parent_id  = property(*right, "父节点");
            auto *line = add<Container>(*right, {
                                                    .height = 1,
                                                    .margin = {0, 9}
            });
            take(line->set_style({.background = colors.border}));
            label(*right, "采样信息", colors.text, 17, 600, {.height = 34});
            scene    = property(*right, "场景 ID");
            sequence = property(*right, "快照序号");
            status   = label(*root, "", colors.secondary_text, 14);
            app.window().set_root(std::move(root));
            take(links.add(app.window().register_shortcut(take(KeyGesture::parse("Ctrl+Q")),
                                                          [this]
                                                          {
                                                              app.request_close();
                                                          })));
            take(links.add(app.window().register_shortcut(take(KeyGesture::parse("F5")),
                                                          [this]
                                                          {
                                                              if (current.client)
                                                              {
                                                                  load();
                                                              }
                                                          })));
            feedback("输入已启用调试端点的应用 ID，然后连接。");
            if (!application->buffer().text().empty())
            {
                load();
            }
        }

        ~Studio()
        {
            links.disconnect_all();
            completion.disconnect();
            scope->request_stop();
        }
    };
} // namespace

int main(int argc, char **argv)
try
{
    std::setlocale(LC_CTYPE, "");
    str               application, endpoint = "native-gui";
    bool              help {}, verbose {};
    CommandLineParser parser;
    take(parser.add_flag("help", help, 'h', "显示帮助"));
    take(parser.add_flag("verbose", verbose, 'v', "输出连接状态和节点编号"));
    take(parser.add_option("application", application, 'a', "ID", "启动时连接指定应用"));
    take(parser.add_option("endpoint", endpoint, 'e', "NAME", "本机端点名称，默认 native-gui"));
    take(parser.parse(CommandLineArguments::from_argv(argc, argv)));
    if (help)
    {
        std::cout << parser.help("simple-studio", "只读检查 NativeGui 应用。\n");
        return 0;
    }
    if (!parser.positionals().empty())
    {
        return 2;
    }
    ApplicationOptions options;
    options.window.title                    = "Simple Studio";
    options.window.width                    = 1060;
    options.window.height                   = 670;
    options.window.size_constraints.minimum = {850, 550};
    options.rendering                       = take(software_backend());
    auto app                                = take(Application::create(std::move(options)));
    {
        Studio studio(*app, std::move(application), std::move(endpoint), verbose);
        take(app->run());
    }
    take(app->shutdown());
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
