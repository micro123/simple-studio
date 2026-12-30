#pragma once
#include "design_model.hpp"
#include <span>

namespace StudioProject
{
    struct SelectionProperty
    {
        str     name, group, literal, label, owner_type;
        TypePtr type;
        bool    mixed {}, locked {}, emphasized {};
        size_t  local {};
        bool    matches(const str &category, std::string_view query) const;
    };

    str    property_label(std::string_view name);
    size_t common_property_order(std::string_view name);

    std::vector<SelectionProperty> common_properties(const UiSourceBuffer &doc, std::span<const size_t> nodes);

    enum class BoxLink
    {
        Single,
        Horizontal,
        Vertical,
        All
    };
    Status change_box(UiSourceBuffer &, u64 revision, size_t node, const str &property, std::array<float, 4> values,
                      BoxLink link, bool reset = false, size_t driver = 0);

    struct StateOption
    {
        VisualState state;
        const char *property, *label;
    };

    inline constexpr StateOption style_states[] {
        {VisualState::Selected, "Selected", "选中"},
        {VisualState::Hover,    "Hover",    "悬停"},
        {VisualState::Pressed,  "Pressed",  "按下"},
        {VisualState::Focused,  "Focused",  "焦点"},
        {VisualState::Disabled, "Disabled", "禁用"},
        {VisualState::Error,    "Error",    "错误"},
    };

    bool is_state_style(const str &name);
    enum class StyleEdit
    {
        Extract,
        Apply,
        Detach,
        Promote
    };
    const UiSourceStyle *resolve_style(const UiSourceSnapshot &, const UiSourceNode &, const str &name);
    Status edit_style(UiSourceBuffer &, size_t node, StyleEdit action, const str &name, const str &property = "Style");
    Status change_literals(UiSourceBuffer &doc, u64 revision, std::span<const size_t> nodes, const str &name,
                           const std::optional<str> &literal);
} // namespace StudioProject
