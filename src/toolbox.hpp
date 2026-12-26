#pragma once
#include "widgets.hpp"

namespace StudioProject
{
    struct StructureRow
    {
        size_t      node {}, depth {};
        Simple::str type, name, caption;
        bool        branch {}, folded {}, instance {}, dynamic {}, read_only {}, locked {}, masked {};
    };

    std::unique_ptr<Simple::NativeGui::Container> structure_item(const StructureRow &,
                                                                 const Simple::NativeGui::FluentPalette &);
    inline constexpr int                          toolbox_row_height = 28;
    const char                                   *control_icon(const Simple::str &type);
    std::unique_ptr<Simple::NativeGui::Container> toolbox_item(const Simple::str &type, Simple::NativeGui::Color ink);
} // namespace StudioProject
