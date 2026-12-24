#include "fixture.hpp"
#include <cstdlib>
#include <libsimple/native_gui/numeric.hpp>
#include <libsimple/core/event/connection_group.hpp>

int main(int argc, char **argv)
try
{
    const str          mode = argc == 2 ? argv[1] : "";
    ApplicationOptions options;
    options.window.title  = "Studio settings fixture";
    options.window.width  = 390;
    options.window.height = 260;
    options.rendering     = take(software_backend());
    auto app              = take(Application::create(std::move(options)));
    auto root             = std::make_unique<Container>();
    take(root->set_layout({.padding = 20, .gap = 12}));
    ConnectionGroup links;
    auto            add = [&](std::unique_ptr<Button> item, str id)
    {
        take(item->set_automation_id(std::move(id)));
        take(item->set_layout({.height = 46}));
        auto *button = item.get();
        root->append(std::move(item));
        return button;
    };
    auto *open   = add(std::make_unique<Button>("Settings"), "Settings");
    auto *repeat = static_cast<ToggleButton *>(add(std::make_unique<ToggleButton>("Repeat"), "Repeat"));
    auto *close  = add(std::make_unique<Button>("Done"), "Done");
    auto  gain   = std::make_unique<Slider>();
    auto *slider = gain.get();
    take(slider->set_automation_id("Gain"));
    take(slider->set_range({0, 100, 5}));
    take(slider->set_layout({.height = 40}));
    take(slider->set_read_only(mode == "--locked"));
    root->append(std::move(gain));
    auto show = [&](bool editing)
    {
        take(slider->set_visibility(editing ? Visibility::Visible : Visibility::Collapsed));
        take(open->set_visibility(editing ? Visibility::Collapsed : Visibility::Visible));
        take(repeat->set_visibility(editing ? Visibility::Visible : Visibility::Collapsed));
        take(close->set_visibility(editing ? Visibility::Visible : Visibility::Collapsed));
        std::cout << (editing ? "open" : "closed") << " repeat=" << repeat->checked() << std::endl;
    };
    take(links.add(open->clicked.connect(
        [&]
        {
            show(true);
            if (mode == "--lost-reply")
            {
                // The action took effect. Terminate the isolated target before the endpoint can reply.
                std::_Exit(0);
            }
        })));
    take(links.add(close->clicked.connect(
        [&]
        {
            show(false);
        })));
    take(links.add(repeat->changed.connect(
        [](bool value)
        {
            std::cout << "toggle=" << value << std::endl;
        })));
    if (mode == "--ambiguous")
    {
        add(std::make_unique<Button>("Another Settings"), "Settings");
    }
    show(false);
    app->window().set_root(std::move(root));
    auto endpoint = take(AutomationEndpoint::start(*app,
                                                   {.application_id     = "studio.record.fixture",
                                                    .allow_read_content = true,
                                                    .allow_actions      = mode != "--readonly",
                                                    .allow_edit         = mode != "--no-edit"}));
    std::cout << "ready" << std::endl;
    take(app->run());
    endpoint.reset();
    take(app->shutdown());
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
