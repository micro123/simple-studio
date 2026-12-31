#pragma once
#include "widgets.hpp"
#include <libsimple/extras/assistant_runtime/panel.hpp>
#include <libsimple/native_gui/docking.hpp>
#include <libsimple/native_gui/ui_source.hpp>
#include <nlohmann/json_fwd.hpp>

namespace StudioProject
{
    using namespace StudioUi;
    Result<Path> configuration_path();

    class NativeAssistant
    {
    public:
        NativeAssistant(Application &, Window &, DockWorkspace &, const FluentPalette &, std::filesystem::path,
                        std::function<void()>, std::function<void()>);
        ~NativeAssistant();
        void open(const nlohmann::json &, std::shared_ptr<UiSourceBuffer>, str prompt, bool send);
        void update();
        void restart();

    private:
        DockWorkspace                                     &dock_;
        TextBlock                                         *scope_ {};
        TimerHandle                                        timer_;
        std::unique_ptr<Agent::Assistant>                  assistant_;
        std::unique_ptr<Simple::NativeGui::AssistantPanel> panel_;
        std::vector<Connection>                            links_;
    };
} // namespace StudioProject
