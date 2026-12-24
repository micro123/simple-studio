#include <libsimple/native_gui/automation_endpoint.hpp>
#include <libsimple/native_gui/buttons.hpp>
#include <iostream>

using namespace Simple;
using namespace Simple::NativeGui;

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

int main()
try
{
    ApplicationOptions options;
    options.window.title                         = "Studio fixture";
    options.runtime.worker_executor.worker_count = 2;
    options.rendering                            = take(software_backend());
    auto app                                     = take(Application::create(std::move(options)));
    auto root                                    = std::make_unique<Container>();
    take(root->set_diagnostic_origin({{}, "Container", "Settings"}));
    auto button = std::make_unique<Button>("Private fixture text");
    take(button->set_diagnostic_origin({{}, "Button", "Reset"}));
    root->append(std::move(button));
    auto group = std::make_unique<Container>();
    take(group->set_diagnostic_origin({{}, "Container", "Playback"}));
    auto child = std::make_unique<TextBox>();
    take(child->set_diagnostic_origin({{}, "TextBox", "Volume"}));
    group->append(std::move(child));
    root->append(std::move(group));
    app->window().set_root(std::move(root));
    WindowOptions extra;
    extra.window.title = "Second fixture";
    auto *second       = take(app->create_window(extra));
    auto  about        = std::make_unique<TextBlock>("About the application");
    take(about->set_diagnostic_origin({{}, "TextBlock", "About"}));
    second->set_root(std::move(about));
    auto endpoint = take(AutomationEndpoint::start(*app, {.application_id = "studio.fixture"}));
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
