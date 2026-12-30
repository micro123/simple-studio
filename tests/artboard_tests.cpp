#include "../src/artboards.hpp"
#include <iostream>
#include <fstream>
#include "../src/profile.hpp"
using namespace StudioProject;

int main(int argc, char **argv)
{
    int  failures = 0;
    auto check    = [&](bool ok, const char *label)
    {
        if (!ok)
        {
            ++failures;
            std::cerr << label << '\n';
        }
    };
    if (argc == 5)
    {
        namespace fs                   = std::filesystem;
        using Json                     = nlohmann::json;
        const fs::path            root = fs::canonical(argv[1]), executable = fs::absolute(argv[2]),
                                  output   = fs::absolute(argv[3]);
        const bool                software = str(argv[4]) == "software";
        std::ifstream             input(root / "Data.gui");
        const str                 source((std::istreambuf_iterator<char>(input)), {});
        auto                      config = StudioUi::take(StudioProfile::read(root, "Data.gui"));
        std::vector<ArtboardSpec> scenes {
            {"empty",     "Empty",     {{"width", 360}, {"height", 600}, {"sample", {{"items", Json::array()}}}},                    2},
            {"full",
             "Full",                   {{"width", 760},
              {"height", 600},
              {"language", "zh-CN"},
              {"sample",
               {{"name", "Long title 中文"},
                {"items", Json::array({{{"key", "a"}, {"title", "One"}}, {{"key", "b"}, {"title", "Two"}}})}}}},
             1                                                                                                                        },
            {"bad",       "Bad",       Json::array(),                                                                                1},
            {"bad-model", "Bad model", {{"sample", {{"count", "invalid"}}}},                                                         1}
        };
        auto result = render_artboards(root, executable, output, "Data.gui", "Data", config,
                                       {
                                           {"Data.gui", source}
        },
                                       scenes, 1, software, {});
        check(bool(result), "batch is not aborted by bad scenes");
        if (result)
        {
            auto batch = *result;
            check(batch->boards.size() == 4, "all scene outcomes preserved");
            check(batch->boards[0].error.empty() && batch->boards[1].error.empty(), "good scenes render");
            check(!batch->boards[2].error.empty() && !batch->boards[3].error.empty(), "bad profile and model isolated");
            check(batch->boards[0].image.width == 720 && batch->boards[0].image.height == 1200, "2x actual pixels");
            auto names = [](const auto &board)
            {
                size_t count = 0;
                if (board.error.empty())
                {
                    for (const auto &node : board.view.at("nodes"))
                    {
                        count += node.at("origin").value("name", str {}) == "Item";
                    }
                }
                return count;
            };
            check(names(batch->boards[0]) == 0 && names(batch->boards[1]) == 2, "empty vs populated dynamic instances");
            check(!fs::exists(output / "view-1-0") && !fs::exists(output / "view-1-3"),
                  "success and failure products retired");
            check(batch->boards[1].view.at("sources").contains("Part.gui"), "imported source digest preserved");
            bool long_translation = false;
            for (const auto &issue : batch->boards[1].analysis.issues)
            {
                if (issue.kind != Simple::NativeGui::LayoutIssueKind::CaptionWidth)
                {
                    continue;
                }
                for (const auto &node : batch->boards[1].view.at("nodes"))
                {
                    if (node.at("id") == issue.node && node.at("origin").value("name", str {}) == "Translated")
                    {
                        long_translation = true;
                    }
                }
            }
            check(long_translation, "long localized resource measured as overflow");
            check(batch->boards[1].view.at("gpu").get<bool>() != software, "reported actual backend");
            const auto owner = batch->boards[1].image.owner;
            auto replay = render_artboards(root, executable, output / "unused", "Data.gui", "Data", config, {}, scenes,
                                           2, software, {}, batch, 0);
            check(bool(replay) && (*replay)->frozen == batch->frozen && (*replay)->boards[1].image.owner == owner,
                  "single refresh shares frozen sources and other image");
        }
        Simple::StopSource cancel;
        cancel.request_stop();
        auto cancelled = render_artboards(root, executable, output / "cancel", "Data.gui", "Data", config,
                                          {
                                              {"Data.gui", source}
        },
                                          scenes, 3, software, cancel.get_token());
        check(!cancelled, "cancelled batch does not render");
        std::cout << (failures ? "FAIL" : "PASS")
                  << ": real static scenes, empty data, scale, isolated failures, shared refresh and cancellation\n";
        return failures != 0;
    }
    std::vector<ArtboardSpec> specs {
        {"a", "板A", {{"width", 360}, {"height", 600}, {"sample", {{"items", nlohmann::json::array()}}}}, 1},
        {"b", "板B", {{"width", 760}, {"height", 600}, {"dark", true}, {"language", "zh-CN"}},            2}
    };
    check(bool(validate_artboards(specs)), "valid independent scenes");
    const auto json = nlohmann::json(specs);
    check(nlohmann::json(json.get<std::vector<ArtboardSpec>>()) == json, "workspace scene roundtrip");
    specs[1].key = "a";
    check(!validate_artboards(specs), "duplicate identity");
    specs[1].key                = "b";
    specs[0].overrides["theme"] = "outside.json";
    check(!validate_artboards(specs), "no path override");
    specs[0].overrides.erase("theme");
    specs[0].overrides["width"] = 127;
    check(!validate_artboards(specs), "dimension bound");
    specs[0].overrides["width"] = 360;
    specs[0].scale              = std::numeric_limits<float>::infinity();
    check(!validate_artboards(specs), "finite scale");
    specs[0].scale = 1;
    specs.resize(5, specs.front());
    check(!validate_artboards(specs), "bounded board count");
    specs = {
        ArtboardSpec {"a", "A", {{"width", 1600}, {"height", 1200}}, 2},
        ArtboardSpec {"b", "B", {{"width", 1600}, {"height", 1200}}, 2},
        ArtboardSpec {"c", "C", {{"width", 1600}, {"height", 1200}}, 2}
    };
    check(!validate_artboards(specs), "aggregate actual pixel budget");
    return failures != 0;
}
