#pragma once
#include "widgets.hpp"
#include <libsimple/core/os/process.hpp>
#ifdef STUDIO_ASSISTANT_WEBVIEW2
#include <libsimple/extras/native_gui_webview2.hpp>
#else
#include <libsimple/extras/native_gui_cef.hpp>
#endif
#include <libsimple/native_gui/docking.hpp>

namespace StudioProject
{
    using namespace StudioUi;

    class AssistantRuntime
    {
    public:
#ifdef STUDIO_ASSISTANT_WEBVIEW2
        AssistantRuntime(int, char **) {}

        void pump() {}

        Status shutdown()
        {
            return {};
        }
#else
        AssistantRuntime(int argc, char **argv): argc_(argc), argv_(argv) {}

        Result<CefEngine *> engine(bool wayland);
        void                pump();
        Status              shutdown();

    private:
        int                        argc_;
        char                     **argv_;
        std::unique_ptr<CefEngine> engine_;
#endif
    };

    class AssistantPanel
    {
    public:
        AssistantPanel(Application &, Window &, DockWorkspace &, AssistantRuntime &, std::function<void()>,
                       std::function<void()> configure, std::function<void()> restart);
        ~AssistantPanel();
        void open(SubProcessOptions);
        void update();
        void restart();
        bool prepare_close(WindowCloseRequest &);

    private:
        void              start();
        void              fail(const char *);
        void              focus();
        void              close_browser();
        Application      &app_;
        Window           &window_;
        DockWorkspace    &workspace_;
        AssistantRuntime &runtime_;
#ifdef STUDIO_ASSISTANT_WEBVIEW2
        NativeViewHost               *view_ {};
        std::unique_ptr<WebView2View> browser_;
#else
        ExternalView            *view_ {};
        std::unique_ptr<CefView> browser_;
#endif
        Container                       *placeholder_ {};
        TextBlock                       *status_ {};
        TextBlock                       *retry_text_ {};
        Button                          *retry_ {};
        Connection                       retry_link_;
        Connection                       configure_link_, restart_link_;
        bool                             service_restart_ {};
        SteadyTimePoint                  restart_deadline_;
        std::optional<SubProcessOptions> options_;
        std::unique_ptr<SubProcess>      process_, refresh_;
        str                              pending_url_;
        SteadyTimePoint                  deadline_ {};
        bool                  starting_ {}, closing_ {}, focus_pending_ {}, context_pending_ {}, restart_pending_ {};
        std::function<void()> open_request_;
    };
} // namespace StudioProject
