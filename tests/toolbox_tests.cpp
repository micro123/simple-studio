#include "../src/toolbox.hpp"
#include <libsimple/native_gui/offscreen.hpp>
#include <libsimple/platform/system_font.hpp>
#include <cmath>
#include <iostream>

using namespace StudioUi;

int main(int argc, char **argv)
try
{
    if (argc != 2)
    {
        return 2;
    }
    auto face    = take(resolve_system_font("sans-serif", U"项目源码"));
    auto surface = take(OffscreenSurface::create(take(software_backend()),
                                                 Platform::Text::FontRegistration {.path       = face.path.to_string(),
                                                                                   .family     = "Studio UI",
                                                                                   .face_index = face.face_index}));
    take(surface->text_service().load_font({.path = argv[1], .family = "Studio Icons", .fallback = true}));
    constexpr auto height  = StudioProject::toolbox_row_height;
    const str      names[] = {"Border",       "Canvas",          "Grid",    "Panel", "Row", "Button",
                              "FlyoutButton", "HyperlinkButton", "双栏表单"};
    auto           root    = std::make_unique<Container>(Flow::Column);
    take(root->set_layout({.padding = 0, .gap = 0}));
    for (const auto &name : names)
    {
        auto row = StudioProject::toolbox_item(name, Color {1, 1, 1, 1});
        take(row->set_style({
            .foreground = Color {1, 1, 1, 1}
        }));
        auto spec    = row->layout();
        spec.height  = height;
        spec.padding = {0, 4};
        take(row->set_layout(spec));
        root->append(std::move(row));
    }
    surface->set_root(std::move(root));
    bool passed = true;
    for (float scale : {1.f, 1.25f, 1.5f, 1.75f, 2.f})
    {
        auto  frame = take(surface->render({180, height * std::size(names)}, scale));
        auto &image = frame.pixels;
        std::cout << scale * 100 << "%";
        for (unsigned i = 0; i < std::size(names); ++i)
        {
            auto middle = [&](int first, int last)
            {
                int top = image.height, bottom = -1;
                for (int y = std::lround((i * height + 2) * scale); y < std::lround(((i + 1) * height - 2) * scale);
                     ++y)
                {
                    for (int x = first; x < last; ++x)
                    {
                        if (std::to_integer<int>(image.pixels[y * image.stride + x * 4 + 3]) > 80)
                        {
                            top    = std::min(top, y);
                            bottom = std::max(bottom, y);
                        }
                    }
                }
                if (bottom < top)
                {
                    throw std::runtime_error("missing ink: " + names[i]);
                }
                return (top + bottom) * .5f;
            };
            int   gap  = std::lround(21 * scale);
            float icon = middle(0, gap), label = middle(gap, image.width);
            std::cout << "  " << names[i] << "=" << label - icon;
            if (std::abs(label - icon) > 1)
            {
                passed = false;
            }
        }
        std::cout << '\n';
    }
    for (bool dark : {true, false})
    {
        auto rows = std::make_unique<Container>(Flow::Column);
        take(rows->set_layout({.gap = 0}));
        const StudioProject::StructureRow samples[] = {
            {1, 0, "Grid", "Root", "", true},
            {2, 1, "Row", "", "", true},
            {3, 2, "TextBlock"},
            {4, 2, "Button", "Theme"},
            {5, 3, "TextBlock"},
            {6, 2, "Button", "Add"}
        };
        for (auto &entry : samples)
        {
            auto item   = StudioProject::structure_item(entry, fluent_palette(dark));
            auto spec   = item->layout();
            spec.height = 27;
            take(item->set_layout(spec));
            rows->append(std::move(item));
        }
        surface->set_root(std::move(rows));
        for (float scale : {1.f, 1.25f, 1.5f, 1.75f, 2.f})
        {
            auto  frame = take(surface->render({240, 27 * std::size(samples)}, scale));
            auto &image = frame.pixels;
            std::cout << "tree " << dark << " " << scale;
            for (unsigned i = 0; i < std::size(samples); ++i)
            {
                auto center = [&](float begin, float end)
                {
                    int top = image.height, bottom = -1;
                    for (int y = std::lround(i * 27 * scale); y < std::lround((i + 1) * 27 * scale); ++y)
                    {
                        for (int x = std::lround(begin * scale); x < std::lround(end * scale); ++x)
                        {
                            if (std::to_integer<int>(image.pixels[y * image.stride + x * 4 + 3]) > 80)
                            {
                                top    = std::min(top, y);
                                bottom = std::max(bottom, y);
                            }
                        }
                    }
                    if (bottom < 0)
                    {
                        throw std::runtime_error("missing tree content " + samples[i].type);
                    }
                    return (top + bottom) * .5f;
                };
                float x     = 18 + 12 * samples[i].depth;
                auto  delta = center(x + 20, 235) - center(x - 1, x + 20);
                std::cout << " " << samples[i].type << "=" << delta;
                if (std::abs(delta) > 1)
                {
                    passed = false;
                }
            }
            std::cout << '\n';
        }
    }
    return passed ? 0 : 1;
}
catch (const std::exception &err)
{
    std::cerr << err.what() << '\n';
    return 2;
}
