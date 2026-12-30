#pragma once
#include "project.hpp"

namespace StudioProject
{
    struct VisualRegion
    {
        str           file, digest;
        u64           revision {};
        UiSourceRange source;
        Rect          bounds;
        bool          operator==(const VisualRegion &) const = default;
    };

    // 候选必须逐字保留范围之前和之后的源码；范围内可包含多个相邻声明。
    inline bool within_visual_region(std::string_view before, std::string_view after, UiSourceRange range)
    {
        if (range.begin > range.end || range.end > before.size())
        {
            return false;
        }
        const auto prefix = before.substr(0, range.begin), suffix = before.substr(range.end);
        return after.size() >= prefix.size() + suffix.size() && after.starts_with(prefix) && after.ends_with(suffix);
    }
} // namespace StudioProject
