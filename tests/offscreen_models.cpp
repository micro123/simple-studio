#include <libsimple/native_gui/offscreen.hpp>
#include <libsimple/native_gui/script_model.hpp>
#include <libsimple/native_gui/text_controls.hpp>
#include <libsimple/image/png.hpp>
#include <libsimple/runtime/runtime.hpp>
#include <libsimple/script/script.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <thread>
using namespace Simple;
using namespace Simple::NativeGui;
using namespace std::chrono_literals;

template <class T>
T checked(Result<T> value)
{
    if (!value)
    {
        throw std::runtime_error(value.error().describe());
    }
    return std::move(*value);
}

void checked(Status value)
{
    if (!value)
    {
        throw std::runtime_error(value.error().describe());
    }
}

void verify(bool condition, const char *message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}
int main(int argc, char **argv)
try
{
    verify(argc == 5, "expected plugins, backend, example and output directory");
    const str  backend = argv[2], example = argv[3];
    const bool books  = example == "books";
    auto       output = std::filesystem::path(argv[4]) / (example + "-" + backend);
    std::filesystem::create_directories(output);
    checked(register_ui_controls());
    checked(register_script_ui_model());
    auto domain = checked(ProcessPluginDomain::create({.search_roots = {Path {argv[1]}}}));
    checked(
        domain->ensure_script_backend({backend, backend == "lua" ? ".lua" : ".py", ScriptResourceLoadMode::Source}));
    auto host     = checked(Runtime::create({.worker_executor = {.worker_count = 1}, .plugins = domain}));
    auto worker   = host->worker_executor()->post_target();
    auto runtime  = checked(ScriptRuntime::create({.plugins           = domain,
                                                   .artifact_resolver = checked(make_vfs_script_artifact_resolver()),
                                                   .scheduler         = host->scheduler()}));
    auto context  = checked(runtime->create_context({.name = "offscreen", .backend = backend, .executor = worker}));
    auto instance = checked(context->create_instance({
        .name   = example,
        .module = {backend, example, example + (backend == "lua" ? ".lua" : ".py"), 1, Path::current()}
    }));
    auto ready    = std::make_shared<std::promise<Status>>();
    auto future   = ready->get_future();
    checked(instance->when_ready(worker,
                                 [ready](Status result)
                                 {
                                     ready->set_value(std::move(result));
                                 }));
    verify(future.wait_for(8s) == std::future_status::ready, "startup timeout");
    checked(future.get());
    auto session =
        checked(ScriptPresentation::create({instance, runtime->exports(), host->main_executor()->post_target()}));
    auto         model   = checked(ScriptUiModel::create(session, {.items = books ? "rows" : ""}));
    auto         surface = checked(OffscreenSurface::create(checked(software_backend())));
    UiComponent *page {};
    auto         mount = [&](str file)
    {
        UiContext ui;
        checked(model->attach(ui));
        auto document = checked(UiDocument::load(Path::current() / file));
        auto root     = checked(document.instantiate_offscreen("Main", std::move(ui)));
        page          = root.get();
        surface->set_root(std::move(root));
    };
    auto wait = [&](auto condition)
    {
        const auto deadline = SteadyClock::now() + 4s;
        for (;;)
        {
            checked(host->main_dispatcher()->dispatch_pending());
            if (model->last_error())
            {
                throw std::runtime_error(model->last_error()->describe());
            }
            if (page->last_error())
            {
                throw std::runtime_error(page->last_error()->describe());
            }
            if (!model->busy && condition())
            {
                break;
            }
            verify(SteadyClock::now() < deadline, "binding timeout");
            std::this_thread::sleep_for(2ms);
        }
    };
    auto click = [&](float x, float y)
    {
        for (bool down : {true, false})
        {
            checked(surface->dispatch(Platform::event::MouseButtonChanged {.pressed = down, .x = x, .y = y}));
        }
    };
    auto key = [&](Platform::Key code)
    {
        for (bool down : {true, false})
        {
            checked(surface->dispatch(Platform::event::KeyChanged {.key = code, .pressed = down}));
        }
    };
    auto capture = [&](str label, Point size, float scale)
    {
        auto frame = checked(surface->render(size, scale));
        if (page->last_error())
        {
            throw std::runtime_error(page->last_error()->describe());
        }
        auto &img = frame.pixels;
        verify(img.width == std::ceil(size.x * scale) && img.height == std::ceil(size.y * scale), "incorrect DPI");
        auto          bytes = checked(Simple::Image::encode_png(img.pixels, img.width, img.height));
        std::ofstream file(output / (label + "-" + std::to_string(int(scale * 96)) + ".png"), std::ios::binary);
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        return std::move(img.pixels);
    };
    mount("Main.gui");
    if (!books)
    {
        wait(
            [&]
            {
                return *checked(instance->property("phase")).as_string() == "Timer ready";
            });
    }
    int count = 0;
    for (float scale : {1.f, 1.5f, 2.f})
    {
        if (!books)
        {
            const Point size {380, 300};
            auto        before = capture("initial", size, scale);
            click(90, 137);
            ++count;
            wait(
                [&]
                {
                    return checked(instance->property("count")).as_signed_integer() == count;
                });
            verify(before != capture("mouse", size, scale), "no mouse change");
            key(Platform::Key::Space);
            ++count;
            wait(
                [&]
                {
                    return checked(instance->property("count")).as_signed_integer() == count;
                });
            capture("keyboard", size, scale);
            auto text = dynamic_cast<TextBlock *>(page->named("Count"));
            verify(text && text->text() == std::to_string(count), "count text mismatch");
        }
        else
        {
            auto day = capture("day", {560, 510}, scale);
            click(374, 44);
            wait(
                []
                {
                    return true;
                });
            verify(day != capture("night", {560, 510}, scale), "no theme change");
            click(374, 44);
            wait(
                []
                {
                    return true;
                });
            click(478, 44);
            wait(
                [&]
                {
                    return *checked(instance->property("window")).as_string() == "edit";
                });
            mount("Edit.gui");
            capture("edit", {430, 275}, scale);
            click(339, 122);
            key(Platform::Key::End);
            checked(surface->dispatch(Platform::event::TextCommitted {.text = "234"}));
            wait(
                [&]
                {
                    return *checked(instance->property("draft")).as_string() == "新分类, -1234";
                });
            capture("input", {430, 275}, scale);
            click(315, 228);
            wait(
                [&]
                {
                    return checked(instance->property("window")).as_string()->empty();
                });
            mount("Main.gui");
            capture("saved", {560, 510}, scale);
            verify(model->items.size() == 3, "expected one saved row");
            click(493, 169);
            wait(
                [&]
                {
                    return *checked(instance->property("window")).as_string() == "confirm";
                });
            mount("Confirm.gui");
            capture("confirm", {410, 185}, scale);
            click(295, 123);
            wait(
                [&]
                {
                    return model->items.size() == 2;
                });
            mount("Main.gui");
            capture("removed", {560, 510}, scale);
        }
    }
    surface->set_root({});
    model->detach();
    checked(runtime->shutdown(SteadyClock::now() + 5s));
    checked(host->shutdown({5s}));
    std::cout << example << " " << backend << " offscreen 96/144/192 passed\n";
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
