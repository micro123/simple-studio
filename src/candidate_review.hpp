#pragma once
#include "widgets.hpp"
#include "preview_snapshot.hpp"
#include "visual_review.hpp"
#include <libsimple/native_gui/ui_source.hpp>
#include <libsimple/native_gui/source_file.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <libsimple/native_gui/popup.hpp>
#include <libsimple/native_gui/image.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <map>

namespace StudioProject
{
    using Simple::str;

    struct ReviewArtifacts: FrozenPreview
    {
        nlohmann::json before, after, disk;
    };

    struct CandidateReview
    {
        using Json = nlohmann::json;

        struct Change
        {
            str                                                name, before, after, disk_before;
            u64                                                revision {};
            bool                                               created {}, disk_absent {};
            std::shared_ptr<Simple::NativeGui::UiSourceBuffer> document;
        };

        str                 id, phase {"preparing"}, message, page, component, diff, tree_diff;
        std::vector<Change> changes;
        std::map<str, Simple::NativeDesigner::SourceFile>                                 unopened;
        std::map<str, std::pair<std::shared_ptr<Simple::NativeGui::UiSourceBuffer>, u64>> versions;
        Json                                                                              config;
        std::optional<VisualRegion>                                                       region;
        std::vector<u8>                                                                   reference;
        str                                                                               reference_name;
        str                                                                               reference_extension;
        std::vector<size_t>                                                               selection;
        size_t                                                                            selected_node {};
        bool                               saving {}, save_confirmed {}, body_enabled {}, narrow {};
        std::shared_ptr<Simple::TaskScope> scope;
        std::optional<Simple::TaskHandle<std::shared_ptr<ReviewArtifacts>>> rendering;
        std::shared_ptr<ReviewArtifacts>                                    artifacts;
        std::shared_ptr<Simple::NativeGui::UiSourceEditGroup>               group;
        std::optional<Simple::TaskHandle<Json>>                             saving_task;
        Simple::NativeGui::FormFlyout                                      *dialog {};
        Simple::NativeGui::TextBlock                                       *status {};
        Simple::NativeGui::TextArea                                        *source {}, *tree {};
        Simple::NativeGui::ImageView                                       *before_image {}, *after_image {};
        Simple::NativeGui::ImageView                                       *reference_image {};
        Simple::NativeGui::Container *images {}, *before_panel {}, *after_panel {}, *reference_panel {};
        Simple::NativeGui::Button    *apply {}, *save {}, *discard {};
        std::map<size_t, bool>        frozen_editors;
        Simple::SteadyTimePoint       checked_at {};
        ~CandidateReview();
    };

    Simple::Result<std::shared_ptr<ReviewArtifacts>>
    render_candidate(std::filesystem::path root, std::filesystem::path executable, std::filesystem::path directory,
                     str page, str component, nlohmann::json config, std::map<str, str> before,
                     std::vector<CandidateReview::Change> changes, bool software, Simple::StopToken stop);
} // namespace StudioProject
