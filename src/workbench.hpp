#pragma once
#include "project_properties.hpp"
#include "widgets.hpp"
#include <libsimple/native_gui/docking.hpp>
#include <libsimple/native_gui/items.hpp>
#include <libsimple/native_gui/inspection_client.hpp>
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/core/os/process.hpp>
#include <deque>

namespace StudioProject
{
    class Workbench
    {
        struct Tab
        {
            TextArea  *editor {};
            DockItem  *item {};
            Connection edited, closing;
        };

        struct Preview
        {
            std::filesystem::path snapshot;
            SubProcess            child;
            TimerHandle           timer;
            SteadyTimePoint       deadline;
            str                   output;
            std::set<str>         controls;
            bool                  ready {}, stale {};

            void release_snapshot();
            ~Preview();
        };

        std::unique_ptr<Preview> preview;
        Path                     preview_host;
        TextBlock               *preview_status {};
        Button                  *stop_preview_button {};
        void                     start_preview(bool alternate = false);
        Container               *navigation {}, *inspector {};
        ListBox                 *properties {}, *references {};
        TextBlock               *detail {}, *count {};
        TextBox                 *input {};
        Button                  *apply {}, *write {};
        bool                     inspecting {};
        Fields                   fields;
        std::vector<size_t>      visible, uses;
        std::optional<Value>     value;
        std::optional<size_t>    inspected;
        u64                      inspected_revision {};
        TextSelection            last_selection {};
        void                     toggle_properties();
        void                     sync_properties(bool rebuild = false);
        void                     select_field(size_t row, bool highlight);
        void                     follow_use();
        void                     apply_field();
        void                     stop_preview(str message);
        void                     preview_note(str message);
        void                     poll_preview();

        Application                   &app;
        Window                        &window;
        std::filesystem::path          root, entry;
        Index                          index;
        FluentPalette                  colors;
        Platform::Text::FontFaceHandle mono;
        ListBox                       *files {}, *outline {};
        DockLayout                    *dock {};
        TextBlock                     *summary {}, *status {}, *runtime {}, *question {};
        Container                     *body {}, *bar {}, *confirm {}, *footer {};
        Button                        *back {}, *save {}, *undo {}, *redo {}, *close {}, *discard {}, *cancel {};
        std::unique_ptr<DockWorkspace> workspace;
        std::map<size_t, Tab>          tabs;
        std::optional<size_t>          active, closing;
        bool                           exiting {}, allow_exit {}, report {}, edited {};
        u64                            revision {};

        struct Jump
        {
            Position      source;
            u64           revision;
            TextSelection selection;
            Point         scroll;
        };

        std::vector<Jump>                 history;
        std::deque<std::function<void()>> pending;
        ConnectionGroup                   links;

        void note(str message);
        void populate(ListBox &, std::vector<str>);
        void refresh_files();
        void outline_for(size_t id);
        void update_buttons();
        void update();
        void open(size_t id, std::optional<UiSourceRange> range = {}, bool focus = false);
        void follow();
        void previous();
        void next_problem();
        void publish();
        void reload();
        void ask(std::optional<size_t> tab);
        void dismiss(bool discard_changes);
        void remove(size_t id, bool discard_changes = false);

    public:
        Workbench(Application &, std::filesystem::path project, std::filesystem::path page, bool light, bool verbose,
                  const str &host_path);
        str locate(const InspectionTree &live, const InspectionTree &original, const InspectionNode &node);
    };
} // namespace StudioProject
