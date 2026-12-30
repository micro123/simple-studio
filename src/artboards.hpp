#pragma once
#include <set>
#include "preview_snapshot.hpp"
#include <libsimple/native_gui/popup.hpp>
#include <libsimple/native_gui/selection.hpp>
#include <libsimple/native_gui/layout_analysis.hpp>
#include <libsimple/native_gui/image.hpp>
#include <libsimple/native_gui/items.hpp>
#include <libsimple/core/execution/task_scope.hpp>

namespace StudioProject
{
    struct ArtboardSpec
    {
        str            key, name;
        nlohmann::json overrides;
        float          scale {1};
    };
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ArtboardSpec, key, name, overrides, scale)

    struct ArtboardImage
    {
        ArtboardSpec                      spec;
        nlohmann::json                    view;
        Simple::Image::Frame              image;
        Simple::NativeGui::LayoutAnalysis analysis;
        str                               conditions, error;
        std::map<str, str>                structure;
        std::map<str, std::vector<str>>   problems;
        std::set<str>                     ambiguous;
        size_t                            unmatched {};
    };

    struct ArtboardBatch
    {
        std::shared_ptr<FrozenPreview> frozen;
        std::vector<ArtboardImage>     boards;
        str                            page, component;
        u64                            generation {};
    };

    Simple::Status validate_artboards(std::span<const ArtboardSpec> specs);
    Simple::Result<std::shared_ptr<ArtboardBatch>>
    render_artboards(std::filesystem::path root, std::filesystem::path executable, std::filesystem::path directory,
                     str page, str component, nlohmann::json config, std::map<str, str> sources,
                     std::vector<ArtboardSpec> specs, u64 generation, bool software, Simple::StopToken stop,
                     std::shared_ptr<ArtboardBatch> previous = {}, std::optional<size_t> only = {});

    struct Artboards
    {
        std::vector<ArtboardSpec>      specs;
        Simple::NativeGui::FormFlyout *dialog {}, *settings {};
        Simple::NativeGui::Container  *cards {};
        Simple::NativeGui::TextBlock  *status {};
        Simple::NativeGui::ComboBox   *selector {}, *scale {}, *theme {}, *sample_mode {};
        Simple::NativeGui::TextBox    *name {}, *width {}, *height {}, *language {};
        std::vector<ArtboardSpec>      editing;
        size_t                         selected {}, editing_index {};
        std::optional<size_t>          only;
        Simple::NativeGui::TextArea   *configuration {};
        Simple::NativeGui::Button     *baseline_button {};

        struct Card
        {
            Simple::NativeGui::Container           *body {};
            Simple::NativeGui::TextBlock           *title {}, *state {}, *selection {}, *comparison {};
            Simple::NativeGui::ImageViewport       *image {};
            Simple::NativeGui::ListBox             *issues {};
            std::vector<str>                        rows;
            std::optional<Simple::NativeGui::Point> press;
        };

        std::vector<Card>                                                 slots;
        std::shared_ptr<Simple::TaskScope>                                scope;
        std::optional<Simple::TaskHandle<std::shared_ptr<ArtboardBatch>>> task;
        std::shared_ptr<ArtboardBatch>                                    current;
        std::vector<ArtboardImage>                                        baseline;
        std::map<str, u64>                                                revisions;
        nlohmann::json                                                    config;
        str                                                               page, component, message, displayed;
        u64                                                               generation {}, next_key {};
        bool                    dirty {true}, requested {}, applying_config {}, profile_invalid {};
        Simple::SteadyTimePoint due {}, checked {};
        ~Artboards();
    };
} // namespace StudioProject
