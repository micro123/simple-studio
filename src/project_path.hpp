#pragma once
#include <filesystem>
#include <string>

namespace StudioProject
{
    // Project file keys are UTF-8 with '/' on both sides of the preview protocol.
    inline std::string project_path(const std::filesystem::path &relative)
    {
        const auto utf8 = relative.generic_u8string();
        return {utf8.begin(), utf8.end()};
    }
} // namespace StudioProject
