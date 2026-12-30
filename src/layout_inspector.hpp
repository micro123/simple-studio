#pragma once
#include "widgets.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/native_gui/layout_analysis.hpp>

namespace StudioProject
{
    struct LayoutInspector
    {
        FormFlyout              *dialog {};
        TextBlock               *summary {}, *status {}, *margin_label {}, *padding_label {}, *content_label {};
        TextArea                *evidence {};
        ListBox                 *issues {}, *ancestors {}, *constraints {};
        ComboBox                *property {}, *link {};
        std::array<TextBox *, 4> edges {};
        TextBox                 *gap {};
        Button                  *apply {}, *reset {}, *apply_gap {};
        std::vector<Simple::NativeGui::LayoutIssue>   problems;
        std::vector<Simple::NativeGui::NodeId>        parents;
        std::vector<std::pair<size_t, UiSourceRange>> origins;
        std::vector<str>                              issue_rows, parent_rows, constraint_rows;
        std::optional<size_t>                         driver;
        str                                           evidence_text;
        u64                                           pending_request {};
        std::filesystem::path                         pending_session;
        Simple::NativeGui::NodeId                     live {};
        std::shared_ptr<StudioCanvas::Frame>          frame;
        u64                                           submitted {}, revision {};
        size_t                                        file {}, node {};
        bool                                          populating {};
        Simple::SteadyTimePoint                       refreshed {};
    };
} // namespace StudioProject
