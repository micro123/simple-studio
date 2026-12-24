#pragma once
#include <libsimple/native_gui/inspection_client.hpp>
#include <algorithm>
#include <array>
#include <format>

namespace StudioLayout
{
    using namespace Simple;
    using namespace Simple::NativeGui;

    inline const InspectionNode *find(const InspectionTree &tree, NodeId id)
    {
        auto it = std::ranges::find(tree.nodes, id, &InspectionNode::id);
        return it == tree.nodes.end() ? nullptr : &*it;
    }

    inline str identity(const InspectionNode &node)
    {
        str                        text   = node.type.empty() ? "Control" : node.type;
        constexpr std::string_view prefix = "Simple.NativeGui.";
        if (text.starts_with(prefix))
        {
            text.erase(0, prefix.size());
        }
        if (!node.name.empty())
        {
            text += "  " + node.name;
        }
        return text + "  #" + std::to_string(node.id);
    }

    inline str parent_label(const InspectionTree &tree, const InspectionNode &node)
    {
        if (!node.parent)
        {
            return "根节点";
        }
        if (auto *parent = find(tree, node.parent))
        {
            return identity(*parent);
        }
        return std::format("#{}  {}", node.parent, tree.truncated ? "样本已截断，未采集父级" : "父级在当前子树外");
    }

    struct Geometry
    {
        std::optional<Rect> intersection;
        str                 summary;
    };

    inline Geometry geometry(const InspectionNode &node)
    {
        if (!node.has_layout)
        {
            return {{}, "尚无已接纳的布局"};
        }
        const auto  b = node.bounds, c = node.clip;
        const float x = std::max(b.x, c.x), y = std::max(b.y, c.y);
        const float w = std::min(b.x + b.width, c.x + c.width) - x, h = std::min(b.y + b.height, c.y + c.height) - y;
        Rect        overlap {x, y, std::max(0.f, w), std::max(0.f, h)};
        if (!b.width || !b.height)
        {
            return {overlap, "控件尺寸为零，交集为空"};
        }
        if (!c.width || !c.height)
        {
            return {overlap, "裁剪框尺寸为零，交集为空"};
        }
        if (w < 0 || h < 0)
        {
            return {overlap, "边界与裁剪框相离，交集为空"};
        }
        if (!w || !h)
        {
            return {overlap, "仅边缘接触，交集为空"};
        }
        str  excess;
        auto side = [&](const char *name, float delta)
        {
            if (delta > 0)
            {
                if (!excess.empty())
                {
                    excess += "  ·  ";
                }
                excess += std::format("{}超出 {} dp", name, delta);
            }
        };
        side("左侧", c.x - b.x);
        side("上侧", c.y - b.y);
        side("右侧", (b.x + b.width) - (c.x + c.width));
        side("下侧", (b.y + b.height) - (c.y + c.height));
        return {overlap, excess.empty() ? "边界在裁剪框内，无法判断文字是否完整" : excess};
    }

    inline str alignment(Alignment value)
    {
        switch (value)
        {
        case Alignment::Start:
            return "起点";
        case Alignment::End:
            return "末端";
        case Alignment::Center:
            return "居中";
        case Alignment::Stretch:
            return "拉伸";
        }
        return "未知";
    }

    inline std::array<str, 7> declaration(const std::optional<Layout> &layout)
    {
        if (!layout)
        {
            return {"未提供布局声明", "—", "—", "—", "—", "—", "—"};
        }
        auto length = [](auto value, const char *fallback = "自动")
        {
            return value ? std::format("{}", *value) : str(fallback);
        };
        auto edges = [](Thickness t)
        {
            return std::format("{}   {}   {}   {}", t.left, t.top, t.right, t.bottom);
        };
        const auto &l = *layout;
        return {std::format("{} × {}", length(l.width), length(l.height)),
                std::format("{} × {}    /    {} × {}", l.min_width, l.min_height, length(l.max_width, "无上限"),
                            length(l.max_height, "无上限")),
                edges(l.padding),
                edges(l.margin),
                std::format("{} dp    /    {}", l.gap, l.flex),
                alignment(l.horizontal_alignment) + "    /    " + alignment(l.vertical_alignment),
                std::format("行 {}   列 {}  /  跨 {} 行 {} 列", length(l.row), length(l.column), l.row_span,
                            l.column_span)};
    }
} // namespace StudioLayout
