#include <libsimple/native_gui/ui_document.hpp>
#include <iostream>
#include <csignal>

using namespace Simple;
using namespace Simple::NativeGui;

template <class T>
T checked(Result<T> result)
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

int main(int argc, char **argv)
try
{
    checked(register_ui_controls());
    ApplicationOptions options;
    options.window.title  = "Studio Native";
    options.window.width  = 480;
    options.window.height = 340;
    options.rendering     = checked(software_backend());
    auto app              = checked(Application::create(std::move(options)));
    auto page             = checked(UiDocument::load(Path {argc > 1 ? argv[1] : "Main.gui"}));
    app->window().set_root(checked(page.instantiate(app->window(), "Main")));
    static volatile std::sig_atomic_t stopping = 0;
    std::signal(SIGTERM,
                [](int)
                {
                    stopping = 1;
                });
    auto timer = checked(app->runtime().scheduler()->schedule_every(
        std::chrono::milliseconds(150), PeriodicPolicy::FixedRateSkip, app->runtime().main_executor(),
        [&]
        {
            if (stopping)
            {
                app->request_close();
            }
        }));
    checked(app->run());
    timer.cancel();
    checked(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
