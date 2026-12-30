#include <libsimple/native_gui/layout_analysis.hpp>
#include <algorithm>
#include <iostream>

using namespace Simple::NativeGui;

int main()
{
    int  failures = 0;
    auto check    = [&](bool ok, const char *name)
    {
        if (!ok)
        {
            ++failures;
            std::cerr << name << '\n';
        }
    };
    DiagnosticSnapshot s;
    s.scene           = 1;
    s.frame.submitted = 4;
    auto node         = [](NodeId id, NodeId parent, Rect bounds)
    {
        DiagnosticNode n;
        n.id     = id;
        n.parent = parent;
        n.bounds = n.clip = bounds;
        n.has_layout      = true;
        n.origin.name     = "node" + std::to_string(id);
        n.origin.type     = "TextBlock";
        auto &e           = n.measured.emplace();
        e.submitted       = 4;
        e.content_box     = bounds;
        return n;
    };
    s.nodes.push_back(node(1, 0, {0, 0, 300, 200}));
    s.nodes.push_back(node(2, 1, {10, 20, 80, 30}));
    auto &e              = *s.nodes.back().measured;
    e.declaration.margin = {2, 3, 4, 5};
    e.scale              = 2;
    e.captions.push_back({60, 130, 16, 20, true, true, false});
    auto result = analyze_layout(s);
    check(result.boxes.size() == 2, "measured boxes");
    check(result.boxes[1].margin == Rect {6, 14, 92, 46}, "scaled LTRB box");
    check(std::ranges::any_of(result.issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::CaptionWidth && i.warning;
                              }),
          "actual caption width");
    e.captions[0] = {100, 50, 40, 10, true, true, false};
    result        = analyze_layout(s);
    check(std::ranges::any_of(result.issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::CaptionWidth &&
                                         i.detail.find("文字高") != std::string::npos;
                              }),
          "intrinsic vertical clipping");
    e.captions[0].drawn = false;
    result              = analyze_layout(s);
    check(result.partial, "zero clip unknown");
    e.captions.clear();
    e.paint_compatible = false;
    result             = analyze_layout(s);
    check(result.partial && result.boxes.size() == 1, "visual transform unknown");
    e.paint_compatible = true;
    e.submitted        = 3;
    check(analyze_layout(s).partial, "reject stale evidence");
    e.submitted = 4;
    s.nodes.push_back(node(3, 1, {15, 25, 20, 20}));
    result = analyze_layout(s);
    check(std::ranges::any_of(result.issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::PossibleOverlap;
                              }),
          "overlap information");
    s.nodes[2].clip = {};
    result          = analyze_layout(s);
    check(std::ranges::none_of(result.issues,
                               [](auto &i)
                               {
                                   return i.kind == LayoutIssueKind::PossibleOverlap;
                               }),
          "clipped siblings not overlapping");
    s.nodes.resize(1);
    auto &scroll           = *s.nodes[0].measured;
    scroll.flow            = Flow::Scroll;
    scroll.scroll_y        = true;
    scroll.scroll_viewport = {300, 200};
    scroll.scroll_extent   = {300, 600};
    s.nodes.push_back(node(2, 1, {0, 400, 100, 20}));
    s.nodes[1].clip = {};
    result          = analyze_layout(s);
    check(std::ranges::any_of(result.issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::ScrollReachable;
                              }),
          "single scroll feasible");
    s.nodes[1].bounds.y = 700;
    check(std::ranges::any_of(analyze_layout(s).issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::ScrollLimited && i.warning;
                              }),
          "scroll extent outside no intersection");
    s.nodes[1].bounds = {0, 100, 100, 300};
    check(std::ranges::any_of(analyze_layout(s).issues,
                              [](auto &i)
                              {
                                  return i.kind == LayoutIssueKind::ScrollLimited && !i.warning;
                              }),
          "larger than viewport partial only");
    s.nodes[1].bounds             = {0, 400, 100, 20};
    s.nodes[0].measured->free_pan = true;
    result                        = analyze_layout(s);
    check(std::ranges::none_of(result.issues,
                               [](auto &i)
                               {
                                   return i.kind == LayoutIssueKind::ScrollReachable;
                               }),
          "freepan conservative");
    s.nodes[0].measured->free_pan = false;
    s.nodes[0].clip.width         = 20;
    check(std::ranges::none_of(analyze_layout(s).issues,
                               [](auto &i)
                               {
                                   return i.kind == LayoutIssueKind::ScrollReachable;
                               }),
          "outer clip conservative");
    s.nodes.clear();
    s.nodes.push_back(node(1, 0, {0, 0, 100, 100}));
    for (unsigned i = 2; i < 400; ++i)
    {
        s.nodes.push_back(node(i, 1, {0, 0, 50, 50}));
    }
    result = analyze_layout(s);
    check(result.partial && result.issues.size() <= 256, "bounded issues and pairs");
    if (!failures)
    {
        std::cout << "PASS: passive box model, caption dimensions, stale/unknown, clipping, scroll and budgets\n";
    }
    return failures != 0;
}
