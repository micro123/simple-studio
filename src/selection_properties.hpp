#pragma once
#include "design_model.hpp"
#include <span>

namespace StudioProject
{
    struct SelectionProperty
    {
        str     name, group, literal;
        TypePtr type;
        bool    mixed {}, locked {};
        size_t  local {};
        bool    matches(const str &category, std::string_view query) const;
    };

    std::vector<SelectionProperty> common_properties(const UiSourceSnapshot &src, std::span<const size_t> nodes);
    Status change_literals(UiSourceBuffer &doc, u64 revision, std::span<const size_t> nodes, const str &name,
                           const std::optional<str> &literal);
} // namespace StudioProject
