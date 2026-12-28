#include "script_session.hpp"
using namespace StudioUi;

Status StudioPreview::ScriptSession::start(Application &app, const Path &entry, const str &backend, const Path &plugins,
                                           UiContext ui, ScriptUiProjectionOptions projection,
                                           std::function<void(Result<UiContext>)> completed)
{
    take(stop());
    if (!plugins_)
    {
        plugins_ = take(ProcessPluginDomain::create({.search_roots = {plugins}}));
    }
    if (auto status = plugins_->ensure_script_backend({backend, entry.extension(), ScriptResourceLoadMode::Source});
        !status)
    {
        return status;
    }
    take(register_script_ui_model());
    auto &host     = app.runtime();
    auto  resolver = take(make_vfs_script_artifact_resolver());
    runtime_       = take(
        ScriptRuntime::create({.plugins = plugins_, .artifact_resolver = resolver, .scheduler = host.scheduler()}));
    auto       context    = take(runtime_->create_context(
        {.name = "studio-run", .backend = backend, .executor = host.worker_executor()->post_target()}));
    const auto deadline   = SteadyClock::now() + std::chrono::seconds(10);
    auto       instance   = take(context->create_instance({
        .name           = "studio-run",
        .module         = {backend, "entry", entry.to_string(), 1, entry.parent()},
        .startup_budget = {.deadline = deadline}
    }));
    const auto generation = ++generation_;
    auto       weak       = weak_from_this();
    return instance->when_ready(
        host.main_executor()->post_target(),
        [weak, generation, instance, target = host.main_executor()->post_target(), ui = std::move(ui),
         projection = std::move(projection), completed = std::move(completed)](Status ready) mutable
        {
            auto self = weak.lock();
            if (!self || generation != self->generation_)
            {
                return;
            }
            if (!ready)
            {
                completed(std::unexpected(ready.error()));
                return;
            }
            auto presentation = ScriptPresentation::create({.instance       = instance,
                                                            .exports        = self->runtime_->exports(),
                                                            .ui_executor    = target,
                                                            .action_timeout = std::chrono::seconds(2)});
            if (!presentation)
            {
                completed(std::unexpected(presentation.error()));
                return;
            }
            auto model = ScriptUiModel::create(*presentation, std::move(projection));
            if (!model)
            {
                completed(std::unexpected(model.error()));
                return;
            }
            self->model_ = *model;
            ui.models.erase("script");
            ui.resources.reset();
            if (auto attached = self->model_->attach(ui); !attached)
            {
                completed(std::unexpected(attached.error()));
                return;
            }
            completed(std::move(ui));
        });
}

Status StudioPreview::ScriptSession::stop()
{
    ++generation_;
    if (model_)
    {
        model_->detach();
    }
    model_.reset();
    auto runtime = std::exchange(runtime_, {});
    return runtime ? runtime->shutdown(SteadyClock::now() + std::chrono::seconds(5)) : Status {};
}

StudioPreview::ScriptSession::~ScriptSession()
{
    (void)stop();
    if (plugins_)
    {
        (void)plugins_->drain(SteadyClock::now() + std::chrono::seconds(5));
    }
}
