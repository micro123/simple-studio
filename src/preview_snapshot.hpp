#pragma once
#include "widgets.hpp"
#include <libsimple/native_gui/source_file.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <map>

namespace StudioProject
{
    using Simple::str;

    struct FrozenPreview
    {
        std::filesystem::path                                    directory, content;
        nlohmann::json                                           config;
        std::map<str, str>                                       sources, gui_dependencies;
        std::map<std::filesystem::path, Simple::FileObservation> dependencies;
        ~FrozenPreview();
    };

    // 与当前工作台同目录、同平台后缀的内置静态宿主。
    std::filesystem::path static_preview_host();

    void           freeze_preview(const std::filesystem::path &root, FrozenPreview &snapshot,
                                  std::vector<std::pair<str, str>> additional_imports, Simple::StopToken stop,
                                  size_t max_gui_bytes = 0);
    nlohmann::json render_static_preview(const std::filesystem::path &executable, const std::filesystem::path &snapshot,
                                         const std::filesystem::path &output, const str &page, const str &component,
                                         bool software, Simple::StopToken stop,
                                         const std::filesystem::path &profile = {}, float scale = 1,
                                         size_t output_budget = 0);
} // namespace StudioProject
