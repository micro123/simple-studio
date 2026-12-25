#include "fixture.hpp"
#include "../examples/counter/samples.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include <numeric>
#include <format>

int main(int argc, char **argv)
try
{
    if (argc == 1)
    {
        std::vector<std::array<std::int64_t, 32>> result(1024);
        auto                                      start = SteadyClock::now();
        for (size_t i = 0; i < result.size(); ++i)
        {
            result[i] = samples(i);
        }
        std::cout << std::chrono::duration_cast<std::chrono::nanoseconds>(SteadyClock::now() - start).count() << '\n';
        for (auto &row : result)
        {
            for (auto i : row)
            {
                std::cout << i << " ";
            }
            std::cout << '\n';
        }
        return 0;
    }
    take(register_ui_controls());
    ApplicationOptions options;
    options.window.title  = "Native Scope";
    options.window.width  = 600;
    options.window.height = 320;
    options.rendering     = take(software_backend());
    auto  app             = take(Application::create(std::move(options)));
    auto &window          = app->window();
    auto  resources       = std::make_shared<UiResources>();
    int   seq             = 0;
    auto  update          = [&]
    {
        auto                                   row = samples(seq++);
        std::map<str, UiResource, std::less<>> values;
        values["script.action"] = str {"Pause"};
        values["script.stats"] =
            std::format("Frame {}     Peak {}     Mean {:.1f}", seq, *std::ranges::max_element(row),
                        std::accumulate(row.begin(), row.end(), 0) / 32.);
        for (int i = 0; i < 32; ++i)
        {
            values[std::format("script.wave[{}]", i)] = s64(row[i]);
        }
        take(resources->set_snapshot(std::move(values)));
    };
    update();
    auto doc = take(UiDocument::load(Path {argv[1]}));
    window.set_root(take(doc.instantiate(window, "Main", {.resources = resources})));
    auto timer      = take(app->runtime().scheduler()->schedule_every(std::chrono::milliseconds(120),
                                                                      PeriodicPolicy::FixedRateSkip,
                                                                      app->runtime().main_executor(),
                                                                      update));
    int  last       = 0;
    auto connection = take(window.presented.connect(
        [&](const FrameStatistics &s)
        {
            if (last == seq)
            {
                return;
            }
            last = seq;
            std::cout << std::format("STUDIO {{\"kind\":\"frame\",\"host_ns\":{},\"submitted\":{},\"calls\":0}}",
                                     std::chrono::duration_cast<std::chrono::nanoseconds>(s.frame_duration).count(),
                                     seq)
                      << std::endl;
            if (seq >= 32)
            {
                app->request_close();
            }
        }));
    take(app->run());
    timer.cancel();
    take(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
