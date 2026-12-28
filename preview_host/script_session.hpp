#pragma once
#include "widgets.hpp"
#include <libsimple/native_gui/script_model.hpp>
#include <libsimple/script/script.hpp>
#include <libsimple/plugin/process_plugin_domain.hpp>

namespace StudioPreview
{
    // One isolated preview's composition of the existing script runtime and presentation APIs.
    class ScriptSession final: public std::enable_shared_from_this<ScriptSession>
    {
    public:
        Simple::Status start(Simple::NativeGui::Application &, const Simple::Path &, const std::string &backend,
                             const Simple::Path &plugins, Simple::NativeGui::UiContext,
                             Simple::NativeGui::ScriptUiProjectionOptions,
                             std::function<void(Simple::Result<Simple::NativeGui::UiContext>)>);
        Simple::Status stop();
        ~ScriptSession();

    private:
        std::shared_ptr<Simple::ProcessPluginDomain>      plugins_;
        std::shared_ptr<Simple::ScriptRuntime>            runtime_;
        std::shared_ptr<Simple::NativeGui::ScriptUiModel> model_;
        u64                                               generation_ {};
    };
} // namespace StudioPreview
