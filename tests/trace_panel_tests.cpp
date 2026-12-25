#include "../src/trace_panel.hpp"
#include <libsimple/native_gui/offscreen.hpp>
#include <libsimple/image/png.hpp>
#include <libsimple/platform/platform.hpp>
#include <fstream>
#include <iostream>

using namespace StudioUi;

int main(int argc, char **argv)
try
{
    auto           surface = take(OffscreenSurface::create(take(software_backend())));
    InspectionTree tree;
    tree.nodes.push_back({.id = 3, .type = "Button", .name = "SaveChangesToAllSelectedDocumentsAndCloseTheEditor"});
    LayoutTrace trace {.node = 3, .state = LayoutTraceState::Accepted, .truncated = true};
    trace.runs = {
        {96,  72,  false},
        {116, 232, true }
    };
    trace.runs_truncated = true;
    trace.steps          = {
        {3, 1, MeasureStep {{144, 50}, {116, 32}, {232, 32}, {144, 50}}                            },
        {3, 1, ArrangeStep {{0, 0, 264, 46}, {0, 0, 232, 62}, {120, 6, 144, 40}, {120, 6, 112, 40}}}
    };
    InputTraceSnapshot input {.session = 1, .dropped = 4};
    input.records = {
        {.sequence        = 5,
         .frame           = 10,
         .target          = 3,
         .receiver        = 3,
         .route           = 4,
         .kind            = InputEvent::Kind::Click,
         .source          = InputSource::Mouse,
         .root_position   = {205, 51},
         .position        = {85, 45},
         .intercepted     = true,
         .consumed        = true,
         .clips_truncated = true}
    };
    for (bool dark : {false, true})
    {
        auto colors = fluent_palette(dark);
        auto root   = std::make_unique<Container>(Flow::Scroll);
        take(root->set_style({.foreground = colors.text, .background = colors.surface, .font_size = 15.f}));
        TracePanel panel(*root, colors, false);
        surface->set_root(std::move(root));
        for (int scale : {1, 2})
        {
            auto capture = [&](str caption)
            {
                auto  frame = take(surface->render({370, 860}, float(scale)));
                auto &img   = frame.pixels;
                if (img.width != 370u * scale || img.height != 860u * scale)
                {
                    throw std::runtime_error("invalid pixel dimensions");
                }
                if (argc > 1)
                {
                    auto          bytes = take(Simple::Image::encode_png(img.pixels, img.width, img.height));
                    std::ofstream file(
                        std::format("{}/{}-{}-{}.png", argv[1], caption, dark ? "dark" : "light", 96 * scale),
                        std::ios::binary);
                    file.exceptions(std::ios::badbit | std::ios::failbit);
                    file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
                }
                return std::move(img.pixels);
            };
            panel.layout(trace, tree);
            auto arranged = capture("arrange");
            panel.step(-1);
            auto measured = capture("measure");
            if (arranged == measured)
            {
                throw std::runtime_error("selection did not change");
            }
            panel.step(1);
            if (arranged != capture("return"))
            {
                throw std::runtime_error("selection did not return");
            }
            // The first step row occupies y=264..296 dp in this two-run example.
            take(surface->dispatch(Platform::event::MouseButtonChanged {.pressed = true, .x = 130, .y = 280}));
            take(surface->dispatch(Platform::event::MouseButtonChanged {.x = 130, .y = 280}));
            const auto clicked = capture("click");
            take(surface->dispatch(Platform::event::KeyChanged {.key = Platform::Key::Right, .pressed = true}));
            take(surface->dispatch(Platform::event::KeyChanged {.key = Platform::Key::Right}));
            const auto   keyed  = capture("key");
            // The rows themselves may be hovered or focused. Compare their detail area.
            const size_t offset = 370 * scale * 350 * scale * 4;
            if (!std::equal(clicked.begin() + offset, clicked.end(), measured.begin() + offset) ||
                !std::equal(keyed.begin() + offset, keyed.end(), arranged.begin() + offset))
            {
                throw std::runtime_error("pointer or keyboard selected a different step");
            }
            surface->reset_input();
            panel.input(input, tree, 3);
            auto delivery = capture("delivery");
            if (delivery == arranged)
            {
                throw std::runtime_error("mode did not change");
            }
            panel.message("布局追踪", "等待下一次布局");
            auto waiting = capture("waiting");
            panel.step(1);
            if (waiting == delivery || waiting != capture("idle"))
            {
                throw std::runtime_error("stale selection");
            }
        }
        surface->set_root({});
    }
}
catch (const std::exception &error)
{
    std::cerr << error.what() << std::endl;
    return 1;
}
