#pragma once
#include "widgets.hpp"

namespace StudioProject
{
    inline constexpr int                          toolbox_row_height = 28;
    const char                                   *control_icon(const Simple::str &type);
    std::unique_ptr<Simple::NativeGui::Container> toolbox_item(const Simple::str &type, Simple::NativeGui::Color ink);
} // namespace StudioProject
