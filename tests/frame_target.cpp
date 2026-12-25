#include "fixture.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/text_controls.hpp>
#include <format>
#include <thread>

using namespace std::chrono_literals;

namespace
{
    struct Pulse final: TextBlock
    {
        bool                                          slow {}, picture {};
        std::shared_ptr<const std::vector<std::byte>> pixels =
            std::make_shared<const std::vector<std::byte>>(8, std::byte {255});

        Pulse(): TextBlock("Pulse   /   No content changes") {}

        void relayout()
        {
            slow = true;
            invalidate_measure();
        }

        void on_draw(DrawContext &ctx) override
        {
            // Isolate a known recording delay from layout and rasterization.
            if (std::exchange(slow, false))
            {
                std::this_thread::sleep_for(22ms);
            }
            TextBlock::on_draw(ctx);
            if (picture)
            {
                take(ctx.image(Simple::Image::Frame {pixels, *pixels, 2, 1, 0, 0, 8}, {5, 5, 24, 12}));
            }
        }
    };
} // namespace

int main()
try
{
    ApplicationOptions options;
    options.window.title                         = "Studio frame fixture";
    options.window.width                         = 460;
    options.window.height                        = 220;
    options.runtime.worker_executor.worker_count = 2;
    if (!std::getenv("STUDIO_TEST_GL"))
    {
        options.rendering = take(software_backend());
    }
    auto  app    = take(Application::create(std::move(options)));
    auto &window = app->window();
    auto  root   = std::make_unique<Container>();
    take(root->set_layout({.padding = 24, .gap = 18}));
    take(root->set_diagnostic_origin({{}, "Column", "Preview"}));
    auto  pulse = std::make_unique<Pulse>();
    auto *view  = pulse.get();
    take(view->set_diagnostic_origin({{}, "TextBlock", "Pulse"}));
    take(view->set_layout({.height = 48, .padding = 10}));
    take(view->set_style({
        .background = Color {.16f, .28f, .40f, 1}
    }));
    root->append(std::move(pulse));
    auto instructions = std::make_unique<TextBlock>(
        "F6   Repeat unchanged redraws\nF7 or press Pulse   One slow layout frame\nF8   Fill the frame history");
    auto *other = instructions.get();
    root->append(std::move(instructions));
    take(register_ui_controls());
    auto resources = std::make_shared<UiResources>();
    take(resources->set_snapshot({
        {"value", str("Idle")}
    }));
    auto page = take(UiDocument::parse(R"(component Main { TextBlock Bound { Text: resource("value"); } })"));
    root->append(take(page.instantiate(window, "Main", {.resources = resources})));
    window.set_root(std::move(root));
    auto        change = take(window.register_shortcut(take(KeyGesture::parse("F9")),
                                                       [&]
                                                       {
                                                    take(resources->set_snapshot({
                                                        {"value", str("Changed")}
                                                    }));
                                                       }));
    TimerHandle timer;
    int         batch {}, remaining {};
    bool        pending {};
    auto        run = [&](int count)
    {
        if (remaining)
        {
            return;
        }
        ++batch;
        remaining = count;
        timer     = take(app->runtime().scheduler()->schedule_every(32ms, PeriodicPolicy::FixedRateSkip,
                                                                    app->runtime().main_executor(),
                                                                    [&]
                                                                    {
                                                                    if (!pending && remaining)
                                                                    {
                                                                        pending = true;
                                                                        view->request_redraw();
                                                                    }
                                                                    }));
    };
    bool toggle {};
    auto local     = take(window.register_shortcut(take(KeyGesture::parse("F5")),
                                                   [&]
                                                   {
                                                   toggle = true;
                                                   }));
    auto update    = take(app->updating.connect(
        [&]
        {
            if (!std::exchange(toggle, false))
            {
                return;
            }
            if (take(window.input_trace()).running)
            {
                take(window.stop_input_trace());
                std::cout << "local stopped" << std::endl;
            }
            else
            {
                take(window.start_input_trace());
                std::cout << "local started" << std::endl;
            }
        }));
    auto pointer   = take(view->input.connect(
        [&](InputEvent &event)
        {
            if (event.kind == InputEvent::Kind::Down && event.button == 0)
            {
                other->request_redraw();
                other->request_redraw();
                view->relayout();
                event.handle();
            }
        }));
    auto periodic  = take(window.register_shortcut(take(KeyGesture::parse("F6")),
                                                   [&]
                                                   {
                                                      run(30);
                                                   }));
    auto slow      = take(window.register_shortcut(take(KeyGesture::parse("F7")),
                                                   [&]
                                                   {
                                                  other->request_redraw();
                                                  other->request_redraw();
                                                  view->relayout();
                                                   }));
    auto image     = take(window.register_shortcut(take(KeyGesture::parse("F4")),
                                                   [&]
                                                   {
                                                   view->picture = !view->picture;
                                                   view->request_redraw();
                                                   }));
    auto overflow  = take(window.register_shortcut(take(KeyGesture::parse("F8")),
                                                   [&]
                                                   {
                                                      run(128);
                                                   }));
    auto presented = take(window.presented.connect(
        [&](const FrameStatistics &s)
        {
            std::cout << std::format("frame={} batch={} ns={} record={} pixels={} layouts={}", s.submitted,
                                     pending ? batch : 0,
                                     std::chrono::duration_cast<std::chrono::nanoseconds>(s.frame_duration).count(),
                                     std::chrono::duration_cast<std::chrono::nanoseconds>(s.timings.record).count(),
                                     s.raster_pixels, s.layout_passes)
                      << std::endl;
            if (std::exchange(pending, false) && !--remaining)
            {
                timer.cancel();
                std::cout << "done=" << batch << std::endl;
            }
        }));
    auto endpoint  = take(AutomationEndpoint::start(*app, {.application_id = "studio.frame"}));
    take(app->run());
    timer.cancel();
    endpoint.reset();
    take(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
