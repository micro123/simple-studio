#include "fixture.hpp"
#include <libsimple/native_gui/numeric.hpp>
#include <libsimple/native_gui/container.hpp>
#include <libsimple/native_gui/text_controls.hpp>
#include <format>

int main()
try
{
    ApplicationOptions options;
    options.window.title                         = "Studio input fixture";
    options.window.width                         = 460;
    options.window.height                        = 380;
    options.runtime.worker_executor.worker_count = 2;
    options.rendering                            = take(software_backend());
    auto  app                                    = take(Application::create(std::move(options)));
    auto &window                                 = app->window();
    window.set_animations_enabled(false);
    take(window.set_background({.08f, .10f, .14f, 1}));
    auto root = std::make_unique<Container>();
    take(root->set_layout({.padding = 24, .gap = 8}));
    take(root->set_diagnostic_origin({{}, "Column", "Cases"}));
    auto anchor = std::make_unique<TextBlock>("F6   Show overlay    Esc   Close");
    take(anchor->set_layout({.height = 32}));
    auto *heading = anchor.get();
    root->append(std::move(anchor));
    unsigned saves {}, covers {};
    auto     save = std::make_unique<Button>("Save");
    take(save->set_layout({.height = 52}));
    take(save->set_diagnostic_origin({{}, "Button", "Save"}));
    auto *button  = save.get();
    auto  clicked = take(save->clicked.connect(
        [&]
        {
            std::cout << "save=" << ++saves << std::endl;
        }));
    root->append(std::move(save));

    auto  scroll = std::make_unique<Container>(Flow::Scroll);
    auto *view   = scroll.get();
    take(view->set_diagnostic_origin({{}, "Scroll", "Levels"}));
    take(view->set_layout({.height = 148}));
    take(view->set_vertical_scrollbar(ScrollBarVisibility::Visible));
    view->set_auto_hide_scroll_bars(false);
    auto  gain   = std::make_unique<Slider>();
    auto *slider = gain.get();
    take(slider->set_layout({
        .width  = 480,
        .height = 60,
        .margin = {12, 100, 0, 250}
    }));
    take(slider->set_diagnostic_origin({{}, "Slider", "Gain"}));
    take(slider->set_pointer_wheel_mode(PointerWheelMode::Always));
    take(slider->set_value(99));
    view->append(std::move(gain));
    view->set_scroll({0, 64});
    root->append(std::move(scroll));
    root->append(std::make_unique<TextBlock>("Wheel up twice on Gain to reach 100 and scroll."));
    window.set_root(std::move(root));
    Connection covered, nested_click;
    NodeId     anchor_id {};
    auto       nested = [&]
    {
        auto child = std::make_unique<Button>("Inner");
        take(child->set_diagnostic_origin({{}, "Button", "Inner"}));
        take(child->set_layout({.width = 220, .height = 52}));
        take(child->set_visual_properties({
            .translation = {70, 0},
            .scale       = .8f
        }));
        nested_click = take(child->clicked.connect(
            []
            {
                std::cout << "inner-click" << std::endl;
            }));
        take(window.open_overlay(anchor_id, std::move(child), {.mode = OverlayMode::Popup, .focus = false}));
    };
    auto toggle = take(window.register_shortcut(
        take(KeyGesture::parse("F6")),
        [&]
        {
            auto cover = std::make_unique<Button>("Overlay");
            take(cover->set_diagnostic_origin({{}, "Button", "Cover"}));
            take(cover->set_layout({.width = 250, .height = 64}));
            take(cover->set_style({
                .background = Color {.14f, .32f, .54f, 1}
            }));
            covered     = take(cover->clicked.connect(
                [&]
                {
                    std::cout << "cover=" << ++covers << std::endl;
                    if (covers == 2)
                    {
                        nested();
                    }
                }));
            auto *outer = cover.get();
            take(window.open_overlay(heading->id(), std::move(cover), {.mode = OverlayMode::Popup, .focus = false}));
            anchor_id = outer->id();
        }));
    // Generate actual focus deliveries past the default 512-record budget.
    auto overflow =
        take(window.register_shortcut(take(KeyGesture::parse("F7")),
                                      [&]
                                      {
                                          for (int i = 0; i < 140; ++i)
                                          {
                                              if (!window.focus(button->id()) || !window.focus(slider->id()))
                                              {
                                                  throw std::runtime_error("Fixture focus change failed");
                                              }
                                          }
                                      }));
    auto presented = take(window.presented.connect(
        [&](const FrameStatistics &)
        {
            const auto t = take(window.input_trace());
            if (window.has_overlay())
            {
                for (const auto &n : take(window.inspect()).nodes)
                {
                    if (n.origin.name == "Inner" && n.has_layout)
                    {
                        std::cout << "inner=" << int(n.bounds.x + 15) << "," << int(n.bounds.y + 25) << std::endl;
                    }
                }
            }
            std::cout << std::format("overlay={} value={} scroll={} running={} records={}", window.has_overlay(),
                                     slider->value(), view->scroll().y, t.running, t.records.size())
                      << std::endl;
        }));
    auto endpoint =
        take(AutomationEndpoint::start(*app, {.application_id = "studio.input", .allow_inspection_control = true}));
    take(app->run());
    endpoint.reset();
    take(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
