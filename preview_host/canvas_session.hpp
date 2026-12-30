#pragma once
#include "widgets.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include "canvas_protocol.hpp"
#include "preview_metrics.hpp"
#include <libsimple/core/event/connection_group.hpp>

namespace StudioPreview
{
    // The worker owns only the page and its design input. All editor chrome lives in Studio.
    class CanvasSession final
    {
    public:
        CanvasSession(Simple::NativeGui::Application &, Simple::NativeGui::UiHost &, const std::filesystem::path &,
                      bool dark);
        void                 loaded(const Simple::NativeGui::UiDocument &);
        void                 update();
        Simple::Result<bool> refresh_properties(const Simple::NativeGui::UiDocument &, bool apply = true);
        std::function<Simple::Status(const std::map<std::string, std::string> &)> validate;

        void presented_version(u64 version)
        {
            source_version_ = version;
        }

        bool running() const noexcept
        {
            return running_;
        }

        std::function<Simple::Status(bool)> changing_mode;

        void set_running(bool value)
        {
            pending_.push_back(
                [this, value]
                {
                    mode(value);
                });
        }

        void run_failed(std::string error)
        {
            pending_.push_back(
                [this, error = std::move(error)]
                {
                    mode(false);
                    notify(error);
                });
        }

        void notify(std::string text);

    private:
        struct Target
        {
            std::shared_ptr<Simple::NativeGui::UiSourceBuffer> document;
            Simple::NativeGui::NodeId                          live {};
            size_t                                             node {};
            std::string                                        file;
        };

        void                                           mode(bool);
        void                                           sample();
        Simple::NativeGui::Window                     &window_;
        Simple::NativeGui::Application                &app_;
        std::string                                    clipboard_;
        Simple::NativeGui::UiHost                     &page_;
        std::filesystem::path                          snapshot_;
        Simple::NativeGui::FluentPalette               colors_;
        Simple::ConnectionGroup                        links_;
        std::vector<Target>                            targets_;
        std::vector<std::function<void()>>             pending_;
        std::optional<Simple::NativeGui::UiDocument>   document_;
        std::optional<Simple::NativeGui::PreviewInput> move_;
        bool                                           running_ {}, picking_ {}, rebuild_ {};
        u64                                            loaded_frame_ {}, serial_ {}, command_ {}, revision_ {};
        Simple::SteadyTimePoint                        sampled_ {};
        StudioCanvas::CommandAck                       command_ack_;
        u64                                            source_version_ {1}, sampled_frame_ {};
    };
} // namespace StudioPreview
