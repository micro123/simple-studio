#pragma once
#include "widgets.hpp"
#include <libsimple/core/os/process.hpp>
#include <libsimple/extras/native_gui_cef.hpp>
#include <libsimple/native_gui/docking.hpp>

namespace StudioProject
{
    using namespace StudioUi;

    class AssistantRuntime
    {
    public:
        AssistantRuntime(int argc, char **argv): argc_(argc), argv_(argv) {}

        Result<CefEngine *> engine(bool wayland);
        void                pump();
        Status              shutdown();

    private:
        int                        argc_;
        char                     **argv_;
        std::unique_ptr<CefEngine> engine_;
    };

    class AssistantPanel
    {
    public:
        AssistantPanel(Application &, Window &, DockWorkspace &, AssistantRuntime &, std::function<void()>);
        ~AssistantPanel();
        void open(SubProcessOptions);
        void update();
        bool prepare_close(WindowCloseRequest &);

    private:
        void                             start();
        void                             fail(const char *);
        void                             focus();
        Application                     &app_;
        Window                          &window_;
        DockWorkspace                   &workspace_;
        AssistantRuntime                &runtime_;
        ExternalView                    *view_ {};
        TextBlock                       *status_ {};
        Button                          *retry_ {};
        Connection                       retry_link_;
        std::optional<SubProcessOptions> options_;
        std::unique_ptr<SubProcess>      process_, refresh_;
        std::unique_ptr<CefView>         browser_;
        str                              pending_url_;
        SteadyTimePoint                  deadline_ {};
        bool                  starting_ {}, closing_ {}, focus_pending_ {}, context_pending_ {}, restart_pending_ {};
        std::function<void()> open_request_;
    };
} // namespace StudioProject
