#include "fixture.hpp"
#include <libsimple/native_gui/preview_settings.hpp>
#include <filesystem>

int main(int argc, char **argv)
try
{
    if (argc != 2 && argc != 3)
    {
        return 2;
    }
    const bool run = argc == 3 && std::string_view(argv[2]).compare("--studio-run") == 0;
    take(register_ui_controls());
    take(NativeDesigner::register_preview_models());
    ApplicationOptions options;
    options.window.title  = "Source fixture";
    options.window.width  = 500;
    options.window.height = 240;
    options.rendering     = take(software_backend());
    auto  app             = take(Application::create(std::move(options)));
    auto &window          = app->window();
    auto  mount           = [&]
    {
        auto  document = take(UiDocument::load(Path {std::filesystem::absolute(argv[1]).native()}));
        auto  page     = take(document.freeze_imports());
        auto  context  = take(NativeDesigner::make_preview_context({.demo = true}, false));
        auto  root     = take(page.instantiate(window, "Main", std::move(context.ui)));
        auto *action   = root->named("Action");
        if (argc == 3 && !run)
        {
            auto pair = std::make_unique<Container>(Flow::Column);
            pair->append(std::move(root));
            auto other = take(NativeDesigner::make_preview_context({.demo = true}, false));
            pair->append(take(page.instantiate(window, "Main", std::move(other.ui))));
            window.set_root(std::move(pair));
        }
        else
        {
            window.set_root(std::move(root));
        }
        if (action && action->layout().width)
        {
            std::cout << "width=" << *action->layout().width << std::endl;
        }
    };
    mount();
    auto reload   = take(window.register_shortcut(take(KeyGesture::parse("F5")), mount));
    auto endpoint = take(AutomationEndpoint::start(*app, {.application_id           = "studio.source.fixture",
                                                          .allow_read_content       = run,
                                                          .allow_actions            = run,
                                                          .allow_edit               = run,
                                                          .allow_inspection_control = run}));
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
