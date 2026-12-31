#pragma once
#include <libsimple/native_gui/external_view.hpp>
#include <libsimple/native_gui/segmented_button.hpp>
#include <libsimple/ipc/stream.hpp>
#include "project_properties.hpp"
#include <libsimple/native_gui/property_grid.hpp>
#include "selection_properties.hpp"
#include "preview_metrics.hpp"
#include "visual_review.hpp"
#include <libsimple/gpu/shared_texture.hpp>
#include <libsimple/native_gui/value_editors.hpp>
#include "regression.hpp"
#include <libsimple/core/execution/task_scope.hpp>
#include "toolbox.hpp"
#include <libsimple/native_gui/command_palette.hpp>
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/selection.hpp>
#include <libsimple/native_gui/popup.hpp>
#include <libsimple/native_gui/menu.hpp>
#include <libsimple/native_gui/messages.hpp>
#include <libsimple/native_gui/docking.hpp>
#include <libsimple/native_gui/workbench_documents.hpp>
#include <libsimple/native_gui/items.hpp>
#include <libsimple/native_gui/tree.hpp>
#include <libsimple/native_gui/image.hpp>
#include <libsimple/native_gui/inspection_client.hpp>
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/core/os/process.hpp>
#include <atomic>
#include <deque>
#include <thread>
#include <nlohmann/json_fwd.hpp>
#include <libsimple/native_gui/native_view_host.hpp>

namespace StudioCanvas
{
    struct Frame;
    struct Node;
} // namespace StudioCanvas

namespace StudioProject
{
    class AssistantRuntime;
    class AssistantPanel;
    class NativeAssistant;
    class ProjectFileTree;
    struct AssistantConfiguration;
    struct CandidateReview;
    struct LayoutInspector;
    struct Artboards;
    Result<str> run_tool(SubProcessOptions options, const str &target, StopToken stop);

    struct Workspace
    {
        std::filesystem::path             file;
        str                               project, entry, host, candidate, active;
        std::vector<str>                  documents, recent;
        std::optional<DockWorkspaceState> layout;
        nlohmann::json                    artboards;

        struct Preset
        {
            DockWorkspaceState dock;
            bool               design {}, full {};
        };

        std::map<str, Preset> presets;
        std::set<str>         pinned;

        struct View
        {
            str           digest;
            str           mode {"canvas"};
            TextSelection selection;
            Point         scroll;
            std::set<str> folded, canvas_locked, canvas_hidden;
            Point         canvas_scroll {};
            float         canvas_zoom {1};
        };

        std::set<str>                favorites, favorite_properties;
        PropertyGridTableState       property_table;
        std::map<str, View>          views;
        bool                         console_open {}, results_open {};
        bool                         light {}, grouped {true}, filtering {};
        void                         load();
        static std::filesystem::path state_dir();
    };

    class Workbench
    {
        struct Launch
        {
            std::unique_ptr<SubProcess>       process;
            std::shared_ptr<InspectionClient> client;
            str                               application, endpoint, versions;
            StudioRegression::Outcome         outcome;
        };

        enum class RunPhase
        {
            Build,
            Start,
            Replay,
            Inspect
        };

        struct Run
        {
            std::filesystem::path                  profile;
            std::shared_ptr<TaskScope>             scope;
            std::optional<TaskHandle<Launch>>      task;
            TaskCompletionConnection               completion;
            TimerHandle                            timer;
            std::unique_ptr<SubProcess>            process;
            std::shared_ptr<std::atomic<RunPhase>> phase;
            RunPhase                               displayed {};
            bool                                   cancelling {};
            TextBlock                             *status {}, *versions {};
            Button                                *build {}, *test {}, *stop {};
            Container                             *results {};
            TextBlock                             *semantic {}, *identity {}, *visual {}, *preset {};
            ImageView                             *thumbnail {};
            Button                                *previous {}, *next {}, *compare {}, *rerun {};

            struct Sample
            {
                str description, image;
            };

            std::vector<Sample> samples;
            size_t              selected {};
            ~Run();
        };

        std::unique_ptr<Run>  run_session;
        static Result<Launch> launch(std::filesystem::path profile, std::filesystem::path directory,
                                     std::filesystem::path page, bool regression, std::atomic<RunPhase> &phase,
                                     StopToken stop);
        void                  start_run(bool regression);
        void                  stop_run();
        void                  run_note(str text);
        void                  poll_run();
        void                  compare_visual();
        void                  select_sample(size_t index);

        struct Tab
        {
            enum class View
            {
                Canvas,
                Split,
                Code
            };
            TextArea     *editor {};
            DockItem     *item {};
            str           key;
            View          view {View::Canvas};
            Container    *body {}, *design_slot {}, *source {};
            Connection    edited;
            str           baseline;
            Point         canvas_scroll {};
            float         canvas_zoom {1};
            bool          pinned {};
            ImageView    *image {};
            Connection    loaded, failed;
            std::set<str> folded, canvas_locked, canvas_hidden;
        };

        struct Preview
        {
            std::filesystem::path        snapshot;
            SubProcess                   child;
            TimerHandle                  timer;
            SteadyTimePoint              deadline;
            str                          output;
            str                          phase {"starting"};
            SteadyTimePoint              started {SteadyClock::now()}, heartbeat {started};
            u64                          texture_serial {}, mapped_serial {};
            str                          page, component;
            std::set<str>                controls;
            bool                         ready {}, stale {}, alternate {}, canvas_state {}, live {}, in_flight {};
            std::optional<bool>          editing, requested_mode;
            StudioCanvas::CommandMetrics metrics;
            str                          failure;
            u64                          texture_version {};
            str                          shown_message;

            struct Transfer
            {
                IpcStream          stream;
                Gpu::SharedTexture texture;
                bool               acknowledged {};
            };

            std::shared_ptr<TaskScope>           texture_scope;
            std::optional<TaskHandle<Transfer>>  texture_task;
            nlohmann::json                       texture_info, pending_texture_info;
            u64                                  pending_texture {}, semantic_revision {}, semantic_texture {};
            bool                                 texture_acknowledging {};
            str                                  texture_id;
            IpcStream                            texture_stream;
            float                                texture_scale {};
            std::shared_ptr<StudioCanvas::Frame> frame;

            struct Edit
            {
                size_t              file, node;
                u64                 revision, request;
                str                 text;
                std::vector<size_t> selection;
            };

            std::optional<Edit>                                              edit;
            bool                                                             validated {};
            u64                                                              source {1}, displayed {}, sent {};
            SteadyTimePoint                                                  due {}, changed_at {}, sent_at {};
            str                                                              launch_profile;
            bool                                                             sent_resources {};
            std::map<std::filesystem::path, std::filesystem::file_time_type> watched;
            bool                                                             resources_changed {};

            void release_snapshot();
            ~Preview();
        };

        std::unique_ptr<Preview> preview;
        bool                     preview_retarget {};
        Connection               canvas_mapping_layout;
        Path                     preview_host;
        std::filesystem::path    preview_log_path;
        str                      preview_log_tail, preview_log_error;
        FormFlyout              *preview_diagnostics {};
        TextArea                *preview_diagnostics_text {};
        TextBlock               *preview_diagnostics_summary {};
        str                      preview_diagnostics_report;
        void                     log_preview(str event, nlohmann::json detail);
        void                     show_preview_diagnostics();
        void                     restart_preview();
        bool                     poll_canvas_texture();
        void                     accept_canvas_texture(u64, const nlohmann::json &);
        void                     update_canvas_semantics();
        void                     confirm_canvas_version();
        TextBlock               *preview_status {};
        Button                  *stop_preview_button {}, *canvas_pick_button {};
        Status                   stage_script_snapshot(const std::filesystem::path &);
        void                     preview_changed(bool resources = false);
        str                      preview_component(const File &, bool follow_selection) const;
        void start_preview(bool alternate = false, bool canvas_state = false, std::optional<bool> editing = {});
        PropertyGrid                    *properties {};
        ComboBox                        *field_selector {};
        Container                       *binding_editor {};
        std::optional<size_t>            selected_field, grid_node;
        str                              reference_caption;
        bool                             expanded_uses {};
        ListBox                         *references {};
        TextBlock                       *detail {}, *count {}, *field_help {};
        Button                          *group_fields {}, *sort_fields {}, *filter_fields {};
        bool                             grouped {true}, filtering {};
        void                             update_property_view();
        std::optional<SelectionProperty> source_property() const;
        TextBox                         *input {};
        Button                          *apply {}, *write {};
        bool                             inspecting {};
        Fields                           fields;
        std::vector<size_t>              visible, uses, selector_rows;
        std::optional<size_t>            selector_page;
        std::optional<Value>             value;
        std::optional<size_t>            inspected;
        u64                              inspected_revision {};
        TextSelection                    last_selection {};
        void                             toggle_panel(const str &key);
        void                             sync_properties(bool rebuild = false);
        void                             show_field_page(size_t row);
        void                             bind_source(size_t node);
        void                             select_field(size_t row, bool highlight);
        void                             follow_use();
        void                             apply_field();
        void                             stop_preview(str message);
        void                             preview_note(str message);
        void                             poll_preview();

        Application                   &app;
        Window                        &window;
        std::filesystem::path          root, entry;
        Index                          index;
        FluentPalette                  colors;
        Platform::Text::FontFaceHandle mono;
        TreeView                      *files {};
        ListBox                       *outline {};
        DockLayout                    *dock {};
        TextBlock                     *summary {}, *status {}, *runtime {}, *question {};
        MessageBar                    *recovery_notice {};
        Container                     *body {}, *bar {}, *confirm {};
        Control                       *popup_anchor {};
        TextBlock                     *position {}, *caption {}, *document_type {}, *document_mode {};
        Container                     *caret_info {};
        Button                        *explorer {}, *inspect_button {}, *symbols_button {};
        bool                           dark {}, browsing {}, outlining {};
        std::optional<size_t>          caret;

        struct ToolPanel
        {
            Container   *slot {}, *destination {};
            UiComponent *content {};
            bool         docked {}, attached {};
        };

        ToolPanel                           design_tools, test_results;
        void                                toggle_tool_panel(bool tools);
        void                                sync_panels();
        Button                             *back {}, *save {}, *undo {}, *redo {}, *close {}, *discard {}, *cancel {};
        std::unique_ptr<DockWorkspace>      workspace;
        std::unique_ptr<WorkbenchDocuments> documents;
        std::optional<WorkbenchClosePrompt> document_prompt;
        std::deque<size_t>                  close_queue;
        size_t                              batch_closed {}, batch_kept {};
        bool                                close_batch {};
        std::function<void()>               after_close_batch;

        struct ClosingCanvas
        {
            size_t file;
            u64    revision;
            NodeId focus;
        };

        std::optional<ClosingCanvas>     closing_canvas;
        std::map<str, Workspace::Preset> presets;
        std::optional<Workspace::Preset> restoring_preset;
        std::map<size_t, Tab>            tabs;
        std::optional<size_t>            active, closing;
        bool                             exiting {}, allow_exit {}, report {}, report_palette {}, edited {};
        u64                              revision {};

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
        Connection                        design_options_layout;

        struct WorkbenchAction
        {
            PaletteCommand        option;
            Button               *button;
            std::function<void()> run;
        };

        std::vector<WorkbenchAction>                actions;
        std::vector<str>                            recent_files;
        std::vector<str>                            project_files;
        std::shared_ptr<ProjectFileTree>            project_tree;
        std::set<str>                               project_expanding;
        std::optional<str>                          project_selection;
        bool                                        project_reveal {};
        str                                         project_file(TreeNodeId) const;
        void                                        select_project_file(str, bool reveal = false);
        void                                        sync_project_files();
        void                                        quick_open(const str &kind);
        void                                        open_local(str name, str member = {});
        void                                        disk_changes(bool reload);
        void                                        close_group(bool right);
        std::vector<str>                            project_documents() const;
        std::vector<std::pair<Control *, Button *>> menu_buttons;
        const Workspace                            &settings;
        bool                                        restoring_workspace {};
        TimerHandle                                 checkpoint;
        bool                                        recovery_pending {}, recovery_blocked {};
        void                                        save_workspace(bool checkpoint_drafts);
        void                                        restore_workspace_views(std::vector<str> &notes);
        void                                        restore_workspace_drafts(std::vector<str> &notes);
        void                                        schedule_checkpoint(bool immediate = false);
        void                                        mark_baseline(size_t id);
        void                                        note(str message);
        void                                        populate(ListBox &, std::vector<str>);
        void                                        refresh_files();
        void                                        outline_for(size_t id);
        void                                        update_buttons();
        void                                        update();
        void open(size_t id, std::optional<UiSourceRange> range = {}, bool focus = false);
        void follow();
        void previous();
        void next_problem();

        struct Issue
        {
            str                             category, name, message;
            size_t                          line {};
            std::shared_ptr<UiSourceBuffer> document;
            u64                             version {};
        };

        std::vector<Issue> issues;
        std::vector<Issue> current_issues() const;
        void               show_issues();
        void               report_issue(str category, str source, size_t line, str message);
        void               locate_issue(const Issue &issue);

        struct Console
        {
            TextBox                                       *command {};
            TextArea                                      *output {};
            std::unique_ptr<SubProcess>                    process;
            TimerHandle                                    timer;
            str                                            source, buffer, errors;
            std::map<str, std::filesystem::file_time_type> inputs;
            bool                                           paused {};
        } console;

        void show_console();
        void console_action(str action);
        void open_line(const str &source, size_t line, const str &summary);
        void poll_debug();

        struct ToolJob
        {
            std::shared_ptr<TaskScope>     scope;
            std::optional<TaskHandle<str>> task;
            TaskCompletionConnection       completion;
            ~ToolJob();
        } tool_job;

        TextBlock *palette_title {};
        void       browse_resources();
        enum class Options
        {
            Bind,
            Event,
            Theme,
            Controls,
            Components,
            Properties,
            StateStyle,
            Data
        };
        void                 design_options(Options kind, str query = {});
        str                  sample_mode;
        std::optional<bool>  preview_dark;
        std::optional<str>   preview_language;
        std::optional<Value> theme_edit;
        ImageView           *resource_thumbnail {};
        void                 rename_resource(std::filesystem::path theme, str key, str replacement);
        void                 compile_translations();
        void                 start_tool(str title, std::function<Result<str>(StopToken)> job,
                                        std::function<void(Result<str>)> complete = {});
        Popup               *suggestions {};
        CommandPalette      *palette {};

        void suggest();
        void show_completion(size_t id, Completion options);
        bool language_service(str method);
        void edit_source(str action);
        enum class StructureEdit
        {
            Insert,
            Remove,
            Up,
            Down,
            Copy,
            Cut,
            Rename,
            ApplyName,
            Wrap,
            Unwrap,
            Paste,
            Duplicate,
            Parent,
            Extract,
            ApplyInput,
            Definition,
            Instances,
            Ask
        };
        Container *design_surface {}, *source_header {}, *source_footer {}, *selection_header {}, *selection_footer {},
            *theme_value_row {};
        ColorPicker                    *attribute_color {};
        TextBox                        *search_attribute {}, *attribute_input {};
        TextBlock                      *attribute_label {}, *attribute_status {}, *selection_label {};
        ComboBox                       *category {};
        Button                         *reset_attribute {}, *apply_attribute {}, *trace_attribute {};
        std::vector<SelectionProperty>  attributes;
        std::optional<size_t>           attribute_index;
        std::vector<size_t>             keep_selection;
        str                             attribute_name, pending_attribute_focus;
        void                            sync_attribute_focus();
        void                            step_attribute(bool previous);
        std::map<str, str>              copied_properties;
        std::set<str>                   favorite_properties;
        std::deque<std::pair<str, str>> property_history;
        std::optional<Position>         origin;
        DiagnosticSnapshot              design_tree;
        void                            refresh_attributes();
        void                            filter_attributes();
        void                            show_attribute();
        void                            write_attribute(bool reset);
        void                            show_origin(const SelectionProperty &field);
        void                            follow_origin();
        UiHost                         *canvas {};
        ExternalView                   *native_canvas {};
        bool                            canvas_running() const;
        void                            canvas_command(const nlohmann::json &);
        void                            canvas_frame(u64 serial);
        void                            canvas_validated(u64 serial);
        void                            map_canvas();
        const StudioCanvas::Node       *canvas_node(NodeId) const;
        Result<Any>                     canvas_value(NodeId, const UiPropertyInfo &) const;
        Result<DiagnosticSnapshot>      canvas_sample(DiagnosticOptions = {}) const;
        PreviewStamp                    canvas_stamp() const;
        NodeId                          canvas_hit(Point) const;
        Result<PreviewLayout>           canvas_layout(NodeId) const;
        Status     canvas_selection(std::span<const NodeId>, PreviewResizeHandles = PreviewResizeHandles::None);
        Status     canvas_highlight(NodeId, PreviewResizeHandles = PreviewResizeHandles::None);
        Status     canvas_outline(std::optional<Rect>, PreviewStamp);
        Status     canvas_visual_state(NodeId, std::optional<VisualState> = {});
        void       canvas_pick();
        TextBlock *design_status {};
        Button    *design_button {}, *insert_node {}, *delete_node {}, *move_up {}, *move_down {};
        ListBox   *structure {};
        Popup     *rename_box {};
        TextBox   *control_name {};
        TextBlock *name_error {}, *name_title {};
        std::function<Status(UiSourceBuffer &, const str &)> accept_text;
        void request_text(str title, str initial, std::function<Status(UiSourceBuffer &, const str &)> accept);
        void request_name(bool style);
        std::vector<StructureRow> tree_rows;
        std::vector<str>          tree_keys;
        std::set<size_t>          canvas_blocked;
        void                      refresh_structure();
        void                      fold_structure(size_t node, bool fold);
        void                      reveal_structure();

        struct DataTool
        {
            str type, body;
        };

        std::map<str, DataTool>  data_tools;
        ComboBox                *toolbox {};
        std::optional<size_t>    design_file;
        u64                      design_revision {};
        size_t                   design_node {};
        bool                     designing {}, canvas_ready {}, canvas_only {}, restore_outline {};
        Container               *design_storage {}, *design_parent {};
        void                     sync_design_layout();
        Button                  *canvas_view {}, *split_view {}, *code_view {}, *gap_less {}, *gap_more {};
        void                     select_view(bool design, bool full, bool remember = false);
        void                     adjust_gap(int delta);
        std::map<size_t, NodeId> mounted;
        std::map<NodeId, size_t> hit_nodes;
        std::vector<size_t>      selected;
        std::vector<str>         clipboard;
        std::set<str>            favorites;
        ScrollView              *viewport {};
        TextBox                 *extract_name {}, *component_value {};
        TextArea                *changes {};
        Container               *component_bar {};
        ComboBox                *component_field {}, *edit_scope {};
        TextBlock               *mount_message {}, *zoom_label {}, *favorite {}, *extract_label {};
        Button                  *extract_button {}, *definition_button {};
        class Guides            *guides {};
        BreadcrumbBar           *selection_path {};
        ContextMenu             *canvas_context {}, *overlap_menu {};
        ConnectionGroup          canvas_context_links, overlap_links;
        Popup                   *inline_popup {};
        TextArea                *inline_text {};
        TextBlock               *inline_status {};
        Control                 *inline_anchor {};

        struct InlineEdit
        {
            size_t        file, node;
            u64           revision;
            UiSourceRange range;
            bool          submitting {};
            u64           request {};
        };

        std::optional<InlineEdit> inline_edit;
        void                      setup_design_experience(Container &grid);
        void                      sync_selection_path();
        void                      edit_canvas_text(size_t node, const DiagnosticNode &geometry);
        void                      finish_inline_text();
        void                      cancel_inline_text();
        void show_canvas_context(Point point, bool overlaps = false, std::optional<DiagnosticSnapshot> sample = {});
        void update_drag_scroll(PreviewInput input, bool palette);
        TimerHandle                 drag_scroll_timer;
        std::optional<PreviewInput> drag_scroll_input;
        bool                        drag_scroll_palette {};
        bool                        drag_scroll_replay {};
        std::optional<size_t>       drag_scroll_file;
        u64                         drag_scroll_revision {};

        struct Gesture
        {
            PreviewStamp  stamp;
            Point         start, scroll;
            size_t        node {};
            PreviewHandle handle {};
            bool          pan {}, box {}, palette {}, moved {}, duplicate {};
            size_t        boundary {};
            bool          columns {};
            Point         grab_offset {};
        };

        std::optional<Gesture>                 gesture;
        std::unique_ptr<DesignSnapshot>        projection;
        std::optional<Extraction>              proposed, extraction;
        std::optional<size_t>                  definition;
        u64                                    design_generation {};
        bool                                   metrics_pending {}, space_pan {}, restore_canvas {};
        void                                   remember_canvas();
        void                                   toggle_design();
        void                                   sync_design();
        Control                               *canvas_navigation {};
        SegmentedButton                       *canvas_mode {};
        bool                                   canvas_navigation_mode {};
        std::optional<std::pair<Point, Point>> canvas_pan;
        bool                                   navigate_canvas(InputEvent &event);
        void                                   set_canvas_navigation(bool enabled);
        void                                   pick_design(size_t node, bool extend = false, bool preserve = false);
        void                                   change_structure(StructureEdit action);
        void setup_design(Container &grid, Button &drag, UiComponent *shell, Container &tree_host);
        void catalog();
        void zoom(float factor);
        void pointer(PreviewInput event, bool palette = false);
        void cancel_drag();
        void decorate();
        void measure_selection();
        void mount_design();
        bool current_design() const;
        void commit_design(const str &text, size_t node, std::vector<size_t> selection = {});
        void drop(const Placement &place, size_t moving);
        void component_info(bool reset);
        void edit_component();
        void extract_node();
        void cancel_extract();
        void sync_extraction();
        bool save_extraction();
        void design_key(const InputEvent &event);

        void   publish();
        Status save_document(size_t id);
        void   reload();
        void   ask(std::optional<size_t> tab);
        void   dismiss(bool discard_changes);
        void   remove(size_t id);
        void   removed(size_t id, bool discard_changes);
        void   close_documents(std::vector<size_t> ids, std::function<void()> completed = {});
        void   advance_close_batch();

    public:
        std::optional<bool> start_page;
        str                 automation_id;

        Workbench(Application &, std::filesystem::path project, std::filesystem::path page, bool light, bool verbose,
                  const Workspace &, AssistantRuntime *);

        void show_preview()
        {
            start_preview();
        }

        void                                    project_center(str button = {});
        void                                    show_home();
        void                                    show_inspector();
        DockItem                               *inspector_pane {};
        std::function<void()>                   build_inspector;
        std::function<nlohmann::json()>         inspect_snapshot;
        ContextMenu                            *output_ask {}, *inspector_ask {};
        Control                                *inspector_focus {};
        ContextMenu                            *source_ask {}, *canvas_ask {};
        void ask_assistant(str prompt = {}, bool project = false, bool send = false, bool source_selection = false);
        void                                    configure_assistant();
        void                                    restart_assistant();
        std::unique_ptr<AssistantConfiguration> assistant_configuration;
        bool                                    assistant_restart_pending {};
        SteadyTimePoint                         assistant_restart_deadline;
        SubProcessOptions                       project_command(std::vector<str> args);
        void                                    open_project_at(str directory);

        void                                  serve_assistant();
        std::jthread                          assistant;
        Platform::FileSelectionId             folder_request;
        bool                                  open_selected_folder {};
        std::unique_ptr<SubProcess>           assistant_process;
        void                                  launch_assistant(SubProcessOptions options, str message);
        std::shared_ptr<int>                  assistant_life = std::make_shared<int>();
        std::unique_ptr<CandidateReview>      candidate_review;
        nlohmann::json                        candidate_request(const nlohmann::json &, const str &scope);
        bool                                  candidate_saving() const;
        bool                                  candidate_current(const CandidateReview &) const;
        std::unique_ptr<LayoutInspector>      layout_inspector;
        std::unique_ptr<Artboards>            artboards;
        std::unique_ptr<struct DesignLibrary> design_library_ui;
        void                                  show_design_library();
        void                                  filter_design_library();
        void                                  select_design_library(size_t row);
        void                                  preview_design_library();
        void                                  poll_design_library();
        void                                  insert_design_library();
        void                                  show_artboards();
        void                                  show_artboard_settings();
        void                                  load_artboard_settings();
        Status                                store_artboard_settings();
        bool                                  artboard_current() const;
        void                                  locate_artboard_node(size_t board, NodeId node);
        void                                  poll_artboards();
        void                                  refresh_artboards(bool force = false);
        void                                  update_artboard_cards();
        void                                  locate_artboard_issue(size_t board, size_t issue);
        void                                  show_layout_inspector();
        void                                  refresh_layout_inspector(bool force = false);
        void                                  edit_layout_box(bool reset, bool gap_only = false);
        void                                  locate_layout_node(NodeId live, bool source = false);
        void                                  poll_candidate();
        void                                  show_candidate();
        void                                  apply_candidate();
        void                                  save_candidate();
        void                                  sync_candidate_documents();

        struct AssistantCapture
        {
            ScreenshotId       request;
            size_t             file;
            u64                revision;
            Rect               bounds;
            std::map<str, str> sources;
            str                token;
        };

        std::optional<AssistantCapture> assistant_capture;
        std::optional<VisualRegion>     visual_region;
        void                            set_visual_region();

#ifdef STUDIO_NATIVE_ASSISTANT
        std::unique_ptr<NativeAssistant> native_assistant;
#elif defined(STUDIO_ASSISTANT_BROWSER)
        std::unique_ptr<AssistantPanel> assistant_panel;
#endif
        ~Workbench();

        std::function<void(str, str, std::shared_ptr<InspectionClient>, std::optional<AutomationNode>)> inspect_run;
        std::function<void()>                                                                           close_inspector;
        str locate(const InspectionTree &live, const InspectionTree &original, const InspectionNode &node);
    };
} // namespace StudioProject
