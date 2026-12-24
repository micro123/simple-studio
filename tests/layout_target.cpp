#include "fixture.hpp"
#include <libsimple/runtime/app/command_line.hpp>
#include <format>

namespace
{
    struct Heading final: Control
    {
        void on_draw(DrawContext &draw) override
        {
            draw.text("Layout inspection", Rect {0, 0, 210, 36}, false);
            draw.text("01 - 04   PRIVATE_CAPTION", Rect {222, 0, 90, 36}, false);
        }
    };

    // This stream contains only fixed fixture labels and diagnostic metadata.
    void record(const DiagnosticSnapshot &sample, const Container *viewport)
    {
        const auto rect = [](Rect r)
        {
            return std::format("[{},{},{},{}]", r.x, r.y, r.width, r.height);
        };
        const auto optional_number = [](auto value)
        {
            return value ? std::format("{}", *value) : "null";
        };
        std::cout << std::format(
            R"({{"window":{},"scene":{},"sequence":{},"frame":{},"bytes":{},"truncated":{},"count":{})",
            u64(sample.window), sample.scene, sample.sequence, sample.frame.submitted, sample.bytes, sample.truncated,
            sample.nodes.size());
        if (viewport && sample.frame.submitted)
        {
            std::cout << std::format(R"(,"viewport":{},"scroll":{})", viewport->scroll_viewport().x,
                                     viewport->scroll().x);
        }
        std::cout << R"(,"nodes":[)";
        bool first = true;
        for (const auto &node : sample.nodes)
        {
            if (!first)
            {
                std::cout << ',';
            }
            first              = false;
            const auto &origin = node.origin;
            const auto &layout = node.layout;
            std::cout << std::format(R"({{"node":{},"parent":{},"type":"{}","name":"{}","has_layout":{},"overlay":{})",
                                     node.id, node.parent, origin.type, origin.name, node.has_layout, node.overlay)
                      << std::format(R"(,"source":{{"file":"{}","line":{},"column":{}}})", origin.source.file,
                                     origin.source.line, origin.source.column)
                      << std::format(R"(,"width":{},"height":{},"margin":[{},{},{},{}])", optional_number(layout.width),
                                     optional_number(layout.height), layout.margin.left, layout.margin.top,
                                     layout.margin.right, layout.margin.bottom)
                      << std::format(R"(,"padding":[{},{},{},{}],"gap":{},"flex":{})", layout.padding.left,
                                     layout.padding.top, layout.padding.right, layout.padding.bottom, layout.gap,
                                     layout.flex)
                      << std::format(R"(,"min_width":{},"min_height":{},"max_width":{},"max_height":{})",
                                     layout.min_width, layout.min_height, optional_number(layout.max_width),
                                     optional_number(layout.max_height))
                      << std::format(R"(,"horizontal_alignment":{},"vertical_alignment":{})",
                                     unsigned(layout.horizontal_alignment), unsigned(layout.vertical_alignment))
                      << std::format(R"(,"row":{},"column":{},"row_span":{},"column_span":{})",
                                     optional_number(layout.row), optional_number(layout.column), layout.row_span,
                                     layout.column_span);
            if (node.has_layout)
            {
                std::cout << R"(,"bounds":)" << rect(node.bounds) << R"(,"clip":)" << rect(node.clip);
            }
            std::cout << '}';
        }
        std::cout << "]}" << std::endl;
    }

    void add_button(Container &view, str name, bool automatic, str caption, bool variant = false)
    {
        auto button = std::make_unique<Button>(std::move(caption));
        take(button->set_diagnostic_origin({
            {variant
                 ? "tests/fixtures/representative/long/path/to/components/settings/controls/automatic-width-button.gui"
                 : "tests/layout_target.cpp",
             __LINE__, 1},
            "Button",
            name
        }));
        button->set_wrap(false);
        Layout layout {
            .height               = 40,
            .padding              = {14, 9},
            .margin               = {120, 6, 0, 0},
            .horizontal_alignment = Alignment::Start
        };
        if (variant)
        {
            layout.padding = {1, 2, 3, 4};
            layout.margin  = {120, 6, 7, 8};
            layout.row = layout.column = 0;
            layout.row_span = layout.column_span = 2;
            layout.flex                          = 1.5f;
            layout.gap                           = 2.5f;
        }
        if (!automatic)
        {
            layout.width = 144;
        }
        take(button->set_layout(layout));
        take(button->set_style({
            .background   = Color {.19f, .33f, .53f, 1},
            .border       = Color {.38f, .61f, .87f, 1},
            .border_width = 1
        }));
        view.append(std::move(button));
    }

    Container *add_case(Container &root, str name, str title, bool automatic, float inset, str caption,
                        bool variant = false)
    {
        auto label = std::make_unique<TextBlock>(name + "    " + title);
        take(label->set_layout({.height = 23}));
        root.append(std::move(label));

        auto view = std::make_unique<Container>(Flow::Scroll);
        take(view->set_diagnostic_origin({
            {"tests/layout_target.cpp", __LINE__, 1},
            "Scroll",
            name + "View"
        }));
        take(view->set_layout({
            .height = 62,
            .margin = {0, 0, inset, 6}
        }));
        take(view->set_horizontal_scrollbar(ScrollBarVisibility::Auto));
        view->set_auto_hide_scroll_bars(false);
        take(view->set_style({
            .background = Color {.125f, .16f, .22f, 1}
        }));

        add_button(*view, name, automatic, std::move(caption), variant);
        auto *result = view.get();
        root.append(std::move(view));
        return result;
    }
} // namespace

int main(int argc, char **argv)
try
{
    bool              large {}, picking {};
    CommandLineParser parser;
    take(parser.add_flag("large", large, 'l', "Use 256 small buttons for the budget probe"));
    take(parser.add_flag("pick", picking, 'p', "Allow interactive control picking"));
    take(parser.parse(CommandLineArguments::from_argv(argc, argv)));
    ApplicationOptions options;
    options.window.title  = "Studio layout fixture";
    options.window.width  = 720;
    options.window.height = 560;
    options.default_font  = Platform::Text::FontRegistration {.path = STUDIO_FIXTURE_FONT, .family = "Lato"};
    options.runtime.worker_executor.worker_count = 2;
    options.rendering                            = take(software_backend());
    auto  app                                    = take(Application::create(std::move(options)));
    auto &window                                 = app->window();
    take(window.set_background({.067f, .09f, .13f, 1}));
    take(window.set_theme({.font_size = 16, .font_family = "Lato"}));
    auto root = std::make_unique<Container>(large && picking ? Flow::Scroll : Flow::Column);
    take(root->set_layout({.padding = 24, .gap = 8}));
    take(root->set_diagnostic_origin({{}, "Container", large ? "Large" : "Cases"}));
    Container *viewport = nullptr;
    Connection scroll, rebuild;
    bool       replace_button = false;
    if (large)
    {
        if (picking)
        {
            scroll = take(window.register_shortcut(take(KeyGesture::parse("F6")),
                                                   [list = root.get()]
                                                   {
                                                       list->set_scroll({0, list->scroll_extent().y});
                                                   }));
        }
        for (int i = 0; i < 256; ++i)
        {
            auto button = std::make_unique<Button>("Apply");
            take(button->set_diagnostic_origin({{}, "Button", std::format("Item{:03}", i)}));
            root->append(std::move(button));
        }
    }
    else
    {
        auto title = std::make_unique<Heading>();
        take(title->set_style({.font_size = 22}));
        take(title->set_layout({.height = 36}));
        root->append(std::move(title));
        add_case(*root, "A1", "Automatic width", true, 0, "Apply", picking);
        add_case(*root, "A2", "Fixed width", false, 0, "Apply");
        viewport = add_case(*root, "A3", "Scroll viewport", false, 200, "Apply");
        add_case(*root, "A4", "Long label", false, 0, "Apply changes to all selected tracks");
        root->append(std::make_unique<TextBlock>("Resize to 480 dp, then press F6 to scroll A3."));
        rebuild = take(window.register_shortcut(take(KeyGesture::parse("F7")),
                                                [&]
                                                {
                                                    replace_button = true;
                                                }));
        scroll  = take(window.register_shortcut(take(KeyGesture::parse("F6")),
                                                [viewport]
                                                {
                                                   viewport->set_scroll(
                                                       {viewport->scroll().x ? 0.f : viewport->scroll_extent().x, 0});
                                                }));
    }
    auto updating = take(app->updating.connect(
        [&]
        {
            if (std::exchange(replace_button, false))
            {
                viewport->clear();
                add_button(*viewport, "A3", false, "Apply");
            }
        }));
    window.set_root(std::move(root));
    constexpr DiagnosticOptions full {.max_bytes = 4 * 1024 * 1024};
    record(take(window.inspect(full)), viewport);
    auto presented = take(window.presented.connect(
        [&](const FrameStatistics &)
        {
            if (large)
            {
                // Isolate omissions during collection from omissions during IPC encoding.
                record(take(window.inspect({.max_bytes = 256 * 1024})), viewport);
            }
            record(take(window.inspect(full)), viewport);
        }));
    auto endpoint =
        take(AutomationEndpoint::start(*app, {.application_id = "studio.layout", .allow_inspection_control = picking}));
    take(app->run());
    endpoint.reset();
    take(app->shutdown());
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
