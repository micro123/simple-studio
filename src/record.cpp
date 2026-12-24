#include "record.hpp"
#include "replay.hpp"
#include "widgets.hpp"
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <libsimple/native_gui/semantic_client.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <iostream>
#include <algorithm>
#include <charconv>

namespace
{
    using namespace StudioUi;
    using namespace std::chrono_literals;
    using Controls = std::vector<SemanticControl>;

    struct Step
    {
        str kind, id, expected;
    };

    str caption(const Step &s)
    {
        if (s.kind == "set_range_value")
        {
            return "设置数值";
        }
        if (s.kind == "assert_range")
        {
            return "断言数值";
        }
        if (s.kind == "invoke")
        {
            return "激活";
        }
        if (s.kind == "toggle")
        {
            return "切换";
        }
        if (s.kind == "wait_visible")
        {
            return "等待可见";
        }
        return s.expected == "checked" ? "断言已开" : s.expected == "unchecked" ? "断言已关" : "断言混合";
    }

    struct Session
    {
        str                             application, endpoint;
        std::unique_ptr<SemanticClient> client;
        WindowId                        window {};

        Result<Controls> sample(StopToken stop)
        {
            const auto end = SteadyClock::now() + 3s;
            if (!client)
            {
                auto connected = SemanticClient::connect(application, endpoint, end, stop);
                if (!connected)
                {
                    return std::unexpected(connected.error());
                }
                client = std::move(*connected);
            }
            auto windows = client->targets(end, stop);
            if (!windows)
            {
                return std::unexpected(windows.error());
            }
            if (windows->size() != 1 || (window != WindowId {} && window != windows->front()))
            {
                return std::unexpected(Error {ErrorKind::Conflict, "studio.record", 0, "需要唯一且稳定的窗口"});
            }
            window = windows->front();
            return client->controls(window, end, stop);
        }
    };

    struct Update
    {
        Controls            controls;
        std::optional<Step> step;
        str                 message;
    };

    Result<Update> execute(Session &session, std::optional<SemanticControl> selection, str kind, double value,
                           StopToken stop)
    {
        auto current = session.sample(stop);
        if (!current)
        {
            return std::unexpected(current.error());
        }
        if (!selection)
        {
            return Update {std::move(*current), {}, "选择目标，再执行语义动作或添加检查。"};
        }
        const auto &old   = *selection;
        auto        found = std::ranges::find(*current, old.id, &SemanticControl::id);
        if (std::ranges::count(*current, old.id, &SemanticControl::id) > 1)
        {
            return std::unexpected(Error {ErrorKind::Conflict, "studio.record", 0, "控件标识重复"});
        }
        if (found == current->end() || found->target.scene != old.target.scene ||
            found->target.node != old.target.node || !found->visible || found->toggle != old.toggle ||
            found->invoke != old.invoke || found->state != old.state || found->read_only != old.read_only ||
            found->range.has_value() != old.range.has_value() ||
            (old.range && (found->range->value != old.range->value || found->range->minimum != old.range->minimum ||
                           found->range->maximum != old.range->maximum || found->range->step != old.range->step)))
        {
            return Update {std::move(*current), {}, "目标已变化，未记录。请重新选择。"};
        }
        Step step {kind, old.id, {}};
        if (kind == "assert_range")
        {
            step.expected = std::format("{}", found->range->value);
        }
        else if (kind == "assert_toggle")
        {
            step.expected = found->state.value();
        }
        else if (kind != "wait_visible")
        {
            if (!found->enabled)
            {
                return Update {std::move(*current), {}, "目标已禁用，未分派动作。"};
            }
            if (kind == "set_range_value")
            {
                step.expected = std::format("{}", value);
            }
            auto receipt = kind == "set_range_value"
                               ? session.client->set_range_value(found->target, value, SteadyClock::now() + 3s, stop)
                               : session.client->perform(found->target,
                                                         kind == "toggle" ? AutomationActionKind::Toggle
                                                                          : AutomationActionKind::Invoke,
                                                         SteadyClock::now() + 3s, stop);
            if (!receipt)
            {
                return std::unexpected(receipt.error());
            }
        }
        return Update {std::move(*current), std::move(step), {}};
    }

    class Recorder
    {
        Application                      &app;
        FluentPalette                     colors;
        str                               output;
        bool                              verbose, stopped {}, published {};
        std::shared_ptr<Session>          session;
        std::shared_ptr<TaskScope>        scope;
        std::optional<TaskHandle<Update>> task;
        TaskCompletionConnection          completion;
        ConnectionGroup                   links;
        Controls                          controls;
        std::vector<Step>                 steps;
        size_t                            selected {}, first_step {};

        struct Row
        {
            Button    *button;
            TextBlock *name, *state;
            Container *marker;
        };

        struct Line
        {
            TextBlock *number, *kind, *name;
        };

        std::array<Row, 6>  rows {};
        std::array<Line, 8> lines {};
        TextBlock          *status {}, *count {}, *position {}, *title {};
        TextBox            *number {};
        Button *perform {}, *wait {}, *check {}, *save {}, *refresh {}, *prev {}, *next {}, *older {}, *newer {};

        void report(str text)
        {
            take(status->set_text(text));
            if (verbose)
            {
                std::cout << "steps=" << steps.size() << " " << text << std::endl;
            }
        }

        void render()
        {
            bool       ready  = !task && !stopped && !published;
            const auto offset = selected / rows.size() * rows.size();
            take(position->set_text(std::format("{} / {}", controls.empty() ? 0 : selected + 1, controls.size())));
            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto &row    = rows[i];
                auto  index  = offset + i;
                bool  exists = index < controls.size();
                take(row.button->set_visibility(exists ? Visibility::Visible : Visibility::Hidden));
                take(row.button->set_enabled(ready && exists));
                if (!exists)
                {
                    continue;
                }
                const auto &control = controls[index];
                const bool  active  = index == selected;
                take(row.name->set_text(control.id));
                take(row.marker->set_style({.background = active ? colors.accent : Color {}}));
                take(row.state->set_text(!control.enabled ? "已禁用"
                                         : control.state  ? (*control.state == "checked"     ? "已开"
                                                             : *control.state == "unchecked" ? "已关"
                                                                                             : "混合")
                                         : control.range  ? std::format("{:.5g}", control.range->value)
                                         : control.invoke ? "按钮"
                                                          : "可见"));
                take(row.button->set_named_styles({
                    {.foreground   = colors.text,
                     .background   = active ? colors.info_surface : colors.surface,
                     .border_width = 0}
                }));
                take(row.button->set_condition_style(VisualState::Hover,
                                                     {.background = active ? colors.info_surface : colors.hover}));
                row.button->set_semantics(control.id, Role::Button);
            }
            auto       item    = controls.empty() ? nullptr : &controls[selected];
            const bool numeric = item && item->range;
            take(number->set_visibility(numeric ? Visibility::Visible : Visibility::Collapsed));
            take(number->set_enabled(ready && numeric && !item->read_only && item->enabled));
            take(title->set_text(numeric ? std::format("{}   当前 {}   [{} … {}]{}", item->id, item->range->value,
                                                       item->range->minimum, item->range->maximum,
                                                       item->read_only ? "  只读" : "")
                                 : item  ? item->id
                                         : "暂无可见的命名控件"));
            auto rename = [](Button *b, str text)
            {
                take(static_cast<TextBlock *>(b->content())->set_text(text));
                b->set_semantics(text, Role::Button);
            };
            rename(perform, numeric ? "设置  F6" : item && item->toggle ? "切换  F6" : "激活  F6");
            rename(check, numeric ? "断言数值  F8" : "断言开关  F8");
            take(perform->set_enabled(ready && item && item->enabled &&
                                      (numeric ? !item->read_only : (item->invoke || item->toggle))));
            take(wait->set_enabled(ready && item));
            take(check->set_enabled(ready && item && (item->state || numeric)));
            take(refresh->set_enabled(ready));
            take(prev->set_enabled(ready && selected > 0));
            take(next->set_enabled(ready && selected + 1 < controls.size()));
            take(older->set_enabled(first_step > 0));
            take(newer->set_enabled(first_step + lines.size() < steps.size()));
            take(save->set_enabled(ready && !steps.empty()));
            take(count->set_text(std::format("录制步骤    {}", steps.size())));
            for (size_t i = 0; i < lines.size(); ++i)
            {
                auto  index   = first_step + i;
                auto &line    = lines[i];
                bool  present = index < steps.size();
                take(line.number->set_text(present ? std::format("{:02}", index + 1) : ""));
                take(line.kind->set_text(present ? caption(steps[index]) : ""));
                take(line.name->set_text(present      ? steps[index].id + ((steps[index].kind == "set_range_value" ||
                                                                            steps[index].kind == "assert_range")
                                                                               ? "   " + steps[index].expected
                                                                               : str {})
                                         : index == 0 ? "尚未记录操作"
                                                      : ""));
            }
        }

        void finish(bool action)
        {
            auto result = task->take_result();
            completion.disconnect();
            task.reset();
            if (!result)
            {
                stopped         = true;
                const auto kind = result.error().kind;
                report(kind == ErrorKind::Conflict            ? "已停止 · 窗口不唯一、已更换或控件标识重复。"
                       : kind == ErrorKind::PermissionDenied  ? "已停止 · 目标未授权语义动作。"
                       : kind == ErrorKind::ResourceExhausted ? "已停止 · 样本不完整或请求超出预算。"
                       : action                               ? "已停止 · 未确认动作结果，请核对目标，勿重复执行。"
                                                              : "已停止 · 连接失败或已断开，请重新录制。");
                render();
                return;
            }
            if (result->step)
            {
                steps.push_back(std::move(*result->step));
                first_step = steps.size() > lines.size() ? steps.size() - lines.size() : 0;
                report(std::format("已记录  {}  ·  {}", caption(steps.back()), steps.back().id));
                if (action)
                {
                    submit({});
                    return;
                }
            }
            else
            {
                report(result->message);
            }
            str old  = controls.empty() ? str {} : controls[selected].id;
            controls = std::move(result->controls);
            std::erase_if(controls,
                          [](const auto &n)
                          {
                              return !n.visible;
                          });
            auto found = std::ranges::find(controls, old, &SemanticControl::id);
            selected   = found == controls.end() ? 0 : size_t(found - controls.begin());
            reset_number();
            render();
        }

        void reset_number()
        {
            if (!controls.empty() && controls[selected].range)
            {
                take(number->set_text(std::format("{}", controls[selected].range->value)));
            }
        }

        void submit(str kind)
        {
            if (task || stopped || published)
            {
                return;
            }
            double value {};
            if (!kind.empty() && controls[selected].range)
            {
                if (kind == "assert_toggle")
                {
                    kind = "assert_range";
                }
                if (kind == "invoke" || kind == "toggle")
                {
                    kind              = "set_range_value";
                    auto input        = number->buffer().text();
                    auto [end, ec]    = std::from_chars(input.data(), input.data() + input.size(), value);
                    const auto &range = *controls[selected].range;
                    if (ec != std::errc {} || end != input.data() + input.size() || !std::isfinite(value) ||
                        value < range.minimum || value > range.maximum)
                    {
                        report("请输入范围内的有限数值，未发送。");
                        return;
                    }
                }
            }
            const bool                     action = kind == "invoke" || kind == "toggle" || kind == "set_range_value";
            std::optional<SemanticControl> current;
            if (!kind.empty())
            {
                current = controls.at(selected);
            }
            auto job = scope->submit(
                [connection = session, current, kind, value](TaskContext &ctx)
                {
                    return execute(*connection, current, kind, value, ctx.stop.stop_token());
                });
            if (!job)
            {
                report("任务未启动。");
                return;
            }
            task       = std::move(*job);
            completion = take(task->connect_completion(app.runtime().main_executor()->post_target(),
                                                       {.run =
                                                            [this, action]
                                                        {
                                                            finish(action);
                                                        },
                                                        .reject = [](Error) {}}));
            render();
            report(action ? "正在核对并执行一次语义动作…" : "正在读取目标状态…");
        }

        void export_test()
        {
            if (!save->enabled())
            {
                return;
            }
            auto quote = [](const str &s)
            {
                return nlohmann::json(s).dump();
            };
            str script = "#!/usr/bin/env python3\n# Simple Studio semantic regression\nAPPLICATION = " +
                         quote(session->application) + "\nENDPOINT = " + quote(session->endpoint) + "\nSTEPS = [\n";
            for (const auto &step : steps)
            {
                script += "    (" + quote(step.kind) + ", " + quote(step.id) + ", " + quote(step.expected) + "),\n";
            }
            script += "]\n\n";
            script += studio_replay;
            auto writer = AtomicFileWriter::create(
                Path {output}, {.durable = true, .expectation = FilePublishExpectation::expected_absent()});
            if (!writer || !writer->write({reinterpret_cast<const u8 *>(script.data()), script.size()}))
            {
                report("无法创建测试，请检查输出目录。");
                return;
            }
            auto outcome = writer->commit();
            published    = outcome.published();
            render();
            report(outcome.succeeded() ? "已导出  " + output
                   : published         ? "已导出，持久化未确认。"
                                       : "导出失败，已有文件不会被覆盖。");
        }

        Button *button(Container &parent, str text, float width, bool primary, std::function<void()> action)
        {
            auto *b       = add<Button>(parent,
                                        {
                                            .width   = width,
                                            .height  = 38,
                                            .padding = {10, 4}
            },
                                        std::move(text));
            auto  caption = std::make_unique<TextBlock>(b->text());
            caption->set_wrap(false);
            take(caption->set_layout(
                {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
            take(b->set_content(std::move(caption)));
            take(apply_fluent_button(*b, colors, primary));
            take(links.add(b->clicked.connect(std::move(action))));
            return b;
        }

        void choose(size_t index)
        {
            if (task || stopped || published || index >= controls.size())
            {
                return;
            }
            selected = index;
            reset_number();
            render();
            report("选中  " + controls[selected].id);
        }

    public:
        Recorder(Application &host, str id, str name, str path, bool light, bool log)
            : app(host), colors(fluent_palette(!light)), output(std::move(path)), verbose(log),
              session(std::make_shared<Session>(Session {std::move(id), std::move(name)})),
              scope(take(TaskScope::create(app.runtime().task_environment(), {.max_outstanding_tasks = 2})))
        {
            auto &window = app.window();
            take(window.set_theme(
                {.foreground = colors.text, .border = colors.border, .accent = colors.focus, .font_size = 15}));
            take(window.set_background(colors.canvas));
            auto root = std::make_unique<Container>(Flow::Grid);
            take(root->set_grid_columns({GridTrack::star()}));
            take(root->set_grid_rows({GridTrack::pixels(40), GridTrack::star(), GridTrack::pixels(26)}));
            take(root->set_layout({
                .padding = {22, 20},
                .gap     = 16
            }));
            auto *header  = add<Container>(*root, {.gap = 16}, Flow::Row);
            auto  middle  = Layout {.vertical_alignment = Alignment::Center};
            auto  stretch = Layout {.flex = 1, .vertical_alignment = Alignment::Center};
            label(*header, "Simple Studio", colors.text, 23, 700, middle);
            label(*header, "语义录制", colors.accent, 16, 600, middle);
            label(*header, session->application, colors.secondary_text, 15, 400, stretch)->set_scroll_on_overflow(true);
            refresh    = button(*header, "刷新  F5", 100, false,
                                [this]
                                {
                                 submit({});
                                });
            save       = button(*header, "导出脚本  Ctrl+S", 164, true,
                                [this]
                                {
                              export_test();
                                });
            auto *body = add<Container>(*root, {.gap = 16}, Flow::Grid);
            take(body->set_grid_columns({GridTrack::star(), GridTrack::star()}));
            take(body->set_grid_rows({GridTrack::star()}));
            auto panel = [&]
            {
                auto *p = add<Container>(*body, {.padding = 18, .gap = 10});
                take(p->set_style({.background = colors.surface}));
                take(p->set_corner_radius(8));
                return p;
            };
            auto *left = panel();
            auto *bar  = add<Container>(*left, {.height = 38, .gap = 8}, Flow::Row);
            label(*bar, "可见控件", colors.text, 18, 600, stretch);
            position = label(*bar, "", colors.secondary_text, 14, 400, middle);
            prev     = button(*bar, "上一个", 76, false,
                              [this]
                              {
                              choose(selected - 1);
                              });
            next     = button(*bar, "下一个", 76, false,
                              [this]
                              {
                              choose(selected + 1);
                              });
            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto &row  = rows[i];
                row.button = add<Button>(*left, {
                                                    .height  = 42,
                                                    .padding = {12, 0}
                });
                auto cells = std::make_unique<Container>(Flow::Grid);
                take(cells->set_grid_columns({GridTrack::pixels(12), GridTrack::star(), GridTrack::pixels(58)}));
                take(cells->set_grid_rows({GridTrack::star()}));
                row.marker = add<Container>(*cells, {.width                = 3,
                                                     .height               = 22,
                                                     .horizontal_alignment = Alignment::Start,
                                                     .vertical_alignment   = Alignment::Center});
                row.name   = label(*cells, "", colors.text, 16, 500, middle);
                row.name->set_scroll_on_overflow(true);
                row.state = label(*cells, "", colors.secondary_text, 14, 400,
                                  {.horizontal_alignment = Alignment::End, .vertical_alignment = Alignment::Center});
                take(row.button->set_content(std::move(cells)));
                take(row.button->set_condition_style(VisualState::Pressed, {.background = colors.pressed}));
                take(links.add(row.button->clicked.connect(
                    [this, i]
                    {
                        choose(selected / rows.size() * rows.size() + i);
                    })));
            }
            add<Container>(*left, {.flex = 1});
            auto *value_bar = add<Container>(*left, {.height = 36, .gap = 8}, Flow::Row);
            title           = label(*value_bar, "", colors.info_text, 16, 600, stretch);
            number          = add<TextBox>(*value_bar, {.width = 112, .height = 36, .padding = 7});
            number->set_semantics("目标值", Role::TextBox);
            take(number->set_style({.background = colors.surface, .border = colors.border, .border_width = 1}));
            title->set_scroll_on_overflow(true);
            auto *tools = add<Container>(*left, {.height = 38, .gap = 8}, Flow::Row);
            perform     = button(*tools, "激活  F6", 100, true,
                                 [this]
                                 {
                                 submit(controls.at(selected).toggle ? "toggle" : "invoke");
                                 });
            wait        = button(*tools, "等待可见  F7", 130, false,
                                 [this]
                                 {
                              submit("wait_visible");
                                 });
            check       = button(*tools, "断言开关  F8", 134, false,
                                 [this]
                                 {
                               submit("assert_toggle");
                                 });
            label(*left, "动作立即执行。Alt+V 编辑数值，断言读取实际状态。", colors.secondary_text, 14);
            auto *right   = panel();
            auto *heading = add<Container>(*right, {.height = 38, .gap = 8}, Flow::Row);
            count         = label(*heading, "", colors.text, 18, 600, stretch);
            older         = button(*heading, "较早", 64, false,
                                   [this]
                                   {
                               first_step = first_step > lines.size() ? first_step - lines.size() : 0;
                               render();
                                   });
            newer         = button(*heading, "较新", 64, false,
                                   [this]
                                   {
                               first_step = std::min(first_step + lines.size(), steps.size() - lines.size());
                               render();
                                   });
            for (auto &line : lines)
            {
                auto *row = add<Container>(*right,
                                           {
                                               .height  = 34,
                                               .padding = {10, 0}
                },
                                           Flow::Grid);
                take(row->set_grid_columns({GridTrack::pixels(42), GridTrack::pixels(96), GridTrack::star()}));
                take(row->set_grid_rows({GridTrack::star()}));
                line.number = label(*row, "", colors.secondary_text, 14, 400, middle);
                line.kind   = label(*row, "", colors.accent, 15, 500, middle);
                line.name   = label(*row, "", colors.text, 15, 400, middle);
                line.name->set_scroll_on_overflow(true);
            }
            add<Container>(*right, {.flex = 1});
            label(*right, "Python 测试脚本", colors.secondary_text, 14);
            label(*right, output, colors.text, 15)->set_scroll_on_overflow(true);
            status = label(*root, "", colors.info_text, 15, 400, middle);
            status->set_scroll_on_overflow(true);
            window.set_root(std::move(root));
            auto key = [&](str gesture, auto fn)
            {
                take(links.add(window.register_shortcut(take(KeyGesture::parse(gesture)), fn)));
            };
            key("Alt+V",
                [this]
                {
                    if (number->enabled())
                    {
                        app.window().focus(number->id());
                    }
                });
            key("F5",
                [this]
                {
                    submit({});
                });
            key("F6",
                [this]
                {
                    if (perform->enabled())
                    {
                        submit(controls[selected].toggle ? "toggle" : "invoke");
                    }
                });
            key("F7",
                [this]
                {
                    if (wait->enabled())
                    {
                        submit("wait_visible");
                    }
                });
            key("F8",
                [this]
                {
                    if (check->enabled())
                    {
                        submit("assert_toggle");
                    }
                });
            key("Alt+Up",
                [this]
                {
                    choose(selected - 1);
                });
            key("Alt+Down",
                [this]
                {
                    choose(selected + 1);
                });
            key("Ctrl+S",
                [this]
                {
                    export_test();
                });
            key("Ctrl+Q",
                [this]
                {
                    app.request_close();
                });
            submit({});
        }

        ~Recorder()
        {
            links.disconnect_all();
            completion.disconnect();
            scope->request_stop();
        }
    };
} // namespace

int run_recorder(const std::string &application, const std::string &endpoint, const std::string &output, bool light,
                 bool verbose)
{
    if (std::filesystem::exists(output))
    {
        std::cerr << "输出文件已存在，请指定新的 .py 文件。\n";
        return 2;
    }
    ApplicationOptions options;
    options.window.title                    = "Simple Studio";
    options.window.width                    = 1060;
    options.window.height                   = 690;
    options.window.size_constraints.minimum = {960, 660};
    options.rendering                       = take(software_backend());
    auto app                                = take(Application::create(std::move(options)));
    {
        Recorder recorder(*app, application, endpoint, output, light, verbose);
        take(app->run());
    }
    take(app->shutdown());
    return 0;
}
