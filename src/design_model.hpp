#pragma once
#include "project.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>

namespace StudioProject
{
    // A private projection of indexed buffers for the public file-based import resolver.
    class DesignSnapshot
    {
        std::filesystem::path directory;

    public:
        DesignSnapshot()                       = default;
        DesignSnapshot(const DesignSnapshot &) = delete;
        ~DesignSnapshot();
        Status                                  stage(const Index &index);
        Path                                    path(const File &file) const;
        Result<std::unique_ptr<UiSourceBuffer>> candidate(const File &file) const;
        Result<UiDocument>                      freeze(const File &file) const;
    };

    struct Placement
    {
        size_t                           parent {}, slot {SIZE_MAX};
        std::vector<std::pair<str, str>> attributes;
        bool                             duplicate {};
    };

    inline const std::map<str, UiSourceTemplate> templates {
        {"侧栏布局",
         {"Row",
          {{"Height", "340"}, {"Padding", "12"}, {"Gap", "16"}},
          {{"Panel",
            {{"Width", "128"},
             {"Padding", "10"},
             {"Gap", "8"},
             {"Background", "\"#20334f\""},
             {"Foreground", "\"#ffffff\""}},
            {{"TextBlock", {{"Text", "\"工作区\""}, {"FontSize", "18"}, {"Height", "36"}}},
             {"Button",
              {{"Text", "\"记录\""}, {"Height", "34"}, {"Foreground", "\"#ffffff\""}, {"Background", "\"#285eb5\""}}},
             {"TextBlock", {{"Text", "\"汇总\""}, {"Padding", "8"}}}}},
           {"Panel", {{"Flex", "1"}, {"Gap", "10"}}}}}                                                           },
        {"数据工具栏",
         {"Row",
          {{"Height", "36"}, {"Gap", "8"}},
          {{"TextBlock",
            {{"Text", "\"记录管理\""}, {"FontSize", "18"}, {"Flex", "1"}, {"VerticalAlignment", "\"Center\""}}},
           {"Button",
            {{"Text", "\"新增\""}, {"Width", "72"}, {"Background", "\"#285eb5\""}, {"Foreground", "\"#ffffff\""}}},
           {"Button", {{"Text", "\"保存\""}, {"Width", "72"}}}}}                                                 },
        {"数据表格",
         {"DataGrid",
          {{"Height", "158"}, {"RowHeight", "30"}},
          {{"GridColumn", {{"Id", "1"}, {"Field", "1"}, {"Title", "\"编号\""}, {"Width", "86"}}},
           {"GridColumn", {{"Id", "2"}, {"Field", "2"}, {"Title", "\"名称\""}, {"Flex", "true"}}},
           {"GridColumn", {{"Id", "3"}, {"Field", "3"}, {"Title", "\"状态\""}, {"Width", "96"}}}}}               },
        {"页尾状态",
         {"TextBlock",
          {{"Text", "\"就绪\""},
           {"Height", "32"},
           {"Padding", "6"},
           {"Background", "\"#e6efff\""},
           {"Foreground", "\"#1d477d\""}}}                                                                       },
        {"分页视图",
         {"TabControl",
          {{"Height", "132"}},
          {{"TabItem", {{"Key", "\"summary\""}, {"Header", "\"摘要\""}}, {{"TextBlock", {{"Text", "\"摘要内容\""}}}}},
           {"TabItem",
            {{"Key", "\"details\""}, {"Header", "\"明细\""}},
            {{"TextBlock", {{"Text", "\"明细内容\""}}}}}}}                                                       },
        {"文件菜单",
         {"MenuButton",
          {{"Text", "\"文件\""}, {"Height", "34"}, {"Width", "88"}},
          {{"MenuItem", {{"Text", "\"新建\""}}}, {"MenuItem", {{"Text", "\"打开\""}}}}}                          },
        {"双栏表单",
         {"Row",
          {{"Gap", "8"}, {"Height", "36"}},
          {{"TextBlock", {{"Text", "\"名称\""}, {"Width", "84"}}}, {"TextBox", {{"Flex", "1"}}}}}                },
        {"操作按钮组",
         {"Row",
          {{"Gap", "8"}, {"Height", "36"}},
          {{"Button", {{"Text", "\"确认\""}, {"Flex", "1"}}}, {"Button", {{"Text", "\"取消\""}, {"Flex", "1"}}}}}},
        {"标题卡片",
         {"Panel",
          {{"Gap", "6"}, {"Padding", "12"}},
          {{"TextBlock", {{"Text", "\"标题\""}, {"FontSize", "20"}}}, {"TextBlock", {{"Text", "\"说明文字\""}}}}}}
    };

    enum class TreeDrop
    {
        Before,
        Inside,
        After
    };
    // Operates on an unpublished candidate. Return the moved roots after reindexing.
    Result<std::vector<size_t>> move_tree_nodes(UiSourceBuffer &doc, std::vector<size_t> ids, size_t target,
                                                TreeDrop edge);
    Result<size_t>              place_node(UiSourceBuffer &doc, size_t moving, const Placement &, const str &type);
    Status                      replace_source(UiSourceBuffer &doc, u64 revision, const str &text);

    enum class CanvasArrange
    {
        Start,
        Center,
        End,
        Distribute
    };

    struct CanvasItem
    {
        size_t node;
        Rect   bounds; // Measured border box in the parent canvas, in dp.
        Point  offset; // Canvas.X/Y, before margin.
    };

    Status arrange_canvas(UiSourceBuffer &doc, std::vector<CanvasItem> items, bool horizontal, CanvasArrange mode);

    Status edit_tracks(UiSourceBuffer &doc, size_t grid, bool columns, std::vector<GridTrack> tracks,
                       std::optional<size_t> removed = {});

    struct Extraction
    {
        size_t owner {};
        u64    revision {};
        str    name, relative, original, changed, definition, diff;
    };

    Result<Extraction> extract(const Index &, size_t owner, size_t node, str name, const DesignSnapshot &);
} // namespace StudioProject
