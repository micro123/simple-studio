#include "../src/selection_properties.hpp"
#include "../src/preview_metrics.hpp"
#include "../src/design_library.hpp"
#include "../src/visual_review.hpp"
#include <algorithm>
#include <iostream>

using namespace StudioProject;
namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    if (argc != 3 || !register_ui_controls())
    {
        return 1;
    }
    int  failures = 0;
    auto check    = [&](bool ok, const char *what)
    {
        if (!ok)
        {
            std::cerr << what << '\n';
            ++failures;
        }
    };

    {
        auto made = UiSourceBuffer::create(
            "component Main { Panel Root { Padding: \"1 2\"; TextBlock Child { Text: \"中文\"; } } }");
        if (!made)
        {
            return 1;
        }
        auto       source            = std::move(*made);
        const auto original_revision = source->revision();
        check(bool(change_box(*source, original_revision, 1, "Padding", {1, 2, 1, 2}, BoxLink::Single)) &&
                  source->revision() == original_revision,
              "same box preserves shorthand and history");
        check(bool(change_box(*source, source->revision(), 1, "Padding", {3, 2, 1, 2}, BoxLink::Horizontal)),
              "box paired edit");
        auto parsed = source->read_literal(TypeDB::instance().snapshot(), source->revision(), 1, "Padding");
        check(parsed && parsed->value<Thickness>().left == 3 && parsed->value<Thickness>().right == 3 &&
                  parsed->value<Thickness>().top == 2,
              "LTRB pairing");
        check(bool(source->undo()), "box undo");
        check(source->text().find("Padding: \"1 2\"") != str::npos, "box undo preserves original");
        const auto text = source->text();
        check(!change_box(*source, source->revision(), 1, "Padding", {-1, 0, 0, 0}, BoxLink::Single) &&
                  source->text() == text,
              "invalid box zero modification");
        check(bool(change_box(*source, source->revision(), 1, "Padding", {1.23456789f, 2, 9.87654321f, 4},
                              BoxLink::Horizontal, false, 2)),
              "right drives horizontal pair");
        parsed = source->read_literal(TypeDB::instance().snapshot(), source->revision(), 1, "Padding");
        check(parsed && parsed->value<Thickness>().left == 9.87654321f &&
                  parsed->value<Thickness>().right == 9.87654321f,
              "float round trip without six digit loss");
        check(bool(change_box(*source, source->revision(), 1, "Padding", {5, 0, 0, 0}, BoxLink::All)), "all edges");
        check(bool(change_box(*source, source->revision(), 1, "Padding", {}, BoxLink::Single, true)),
              "reset local box");
        check(source->text().find("Padding:") == str::npos, "reset removes local property");
    }

    {
        StudioCanvas::CommandMetrics metrics;
        const auto                   now = SteadyClock::now();
        metrics.published(80, now - std::chrono::milliseconds(10));
        metrics.published(90, now - std::chrono::milliseconds(5));
        StudioCanvas::CommandAck ack;
        ack.processed = 1;
        ack.bytes     = 80;
        ack.batch = ack.max_batch = ack.batches = 1;
        ack.inputs[3]                           = 1;
        metrics.acknowledge(nlohmann::json(ack), now);
        check(metrics.pending.size() == 1 && metrics.pending_bytes == 90 && metrics.recent_ms == 10,
              "ACK measures host clock and drains only acknowledged commands");
        metrics.acknowledge(nlohmann::json(ack), now);
        check(metrics.pending.size() == 1, "duplicate ACK does not consume pending command");
        auto rejected = [&](nlohmann::json value)
        {
            try
            {
                metrics.acknowledge(value, now);
                return false;
            }
            catch (const std::exception &)
            {
                return true;
            }
        };
        auto invalid         = nlohmann::json(ack);
        invalid["processed"] = u64(3);
        check(rejected(invalid), "reject ACK beyond sent sequence");
        invalid["processed"] = u64(0);
        check(rejected(invalid), "reject regressed ACK");
        invalid              = nlohmann::json(ack);
        invalid["processed"] = u64(2);
        invalid["bytes"]     = u64(80);
        check(rejected(invalid), "reject ACK whose processed count contradicts batch and bytes");
        invalid          = nlohmann::json(ack);
        invalid["bytes"] = -1;
        check(rejected(invalid), "reject negative byte count before unsigned conversion");
        ack.processed = 2;
        ack.bytes     = 170;
        ack.batches   = 2;
        metrics.acknowledge(nlohmann::json(ack), now);
        check(metrics.pending.empty() && !metrics.pending_bytes && metrics.peak_ms == 10,
              "ACK catches up and retains RTT peak");
        check(!metrics.accepts(8 * 1024 * 1024 + 1), "reject oversized message at queue boundary");
        for (int i = 0; i < 4096; ++i)
        {
            metrics.published(1, now);
        }
        check(!metrics.accepts(1), "bounded pending command count");
        StudioCanvas::CommandMetrics replacement;
        check(replacement.sent == 0 && replacement.pending.empty(), "new session does not inherit old ACK state");
    }

    {
        const str original = "style Base { FontSize: 11; }\r\ncomponent Main { Panel Root {\r\n"
                             " Button A { FontSize: 18; /* stay */ Background: \"#123456\"; Text: \"one\"; }\r\n"
                             " Button B { FontSize: 24; } } }";
        auto      page     = UiSourceBuffer::create(original);
        if (!page || !(**page).snapshot())
        {
            return 1;
        }
        auto &doc = **page;
        check(!edit_style(doc, 2, StyleEdit::Extract, "Base") && !edit_style(doc, 2, StyleEdit::Extract, "bad name") &&
                  doc.text() == original,
              "reject conflicting style");
        check(bool(edit_style(doc, 2, StyleEdit::Extract, "Card")) && doc.text().contains("style Card {\r\n") &&
                  doc.text().contains("Style: \"Card\"; /* stay */") && doc.text().contains("Text: \"one\";"),
              "extract style");
        auto extracted = doc.text();
        check(bool(edit_style(doc, 3, StyleEdit::Apply, "Card")) &&
                  doc.text().contains("Style: \"Card\"; FontSize: 24;"),
              "apply style");
        check(bool(edit_style(doc, 3, StyleEdit::Promote, "Card")) && !doc.text().contains("FontSize: 18;") &&
                  doc.text().contains("FontSize: 24;"),
              "promote override");
        check(bool(edit_style(doc, 3, StyleEdit::Detach, "")) && !doc.text().contains("Button B { Style:"),
              "detach style");
        check(doc.undo() && doc.undo() && doc.undo() && doc.text() == extracted && doc.undo() && doc.text() == original,
              "undo style edits");
        const str colors = R"(style Warm { Background: "#bb3300"; }
style Cool { Foreground: "#00aaff"; }
style Large { FontSize: 20; }
component Main { ToggleButton A { Style: "Large"; /* keep */ Hover: "Cool"; } })";
        auto      states = UiSourceBuffer::create(colors);
        check(states && !edit_style(**states, 1, StyleEdit::Apply, "Large", "Selected") && !(**states).can_undo(),
              "reject geometry in state styles");
        check(states && edit_style(**states, 1, StyleEdit::Apply, "Warm", "Selected") &&
                  edit_style(**states, 1, StyleEdit::Apply, "Warm", "Hover") &&
                  (**states).text().contains(R"(Selected: "Warm"; Style: "Large"; /* keep */ Hover: "Warm";)") &&
                  edit_style(**states, 1, StyleEdit::Detach, "", "Hover") && !(**states).text().contains("Hover:") &&
                  (**states).undo() && (**states).undo() && (**states).undo() && (**states).text() == colors,
              "apply replace detach and undo color states");
        auto shared = UiSourceBuffer::create(R"(style Tint { Background: "#113355"; } component Main {
          Panel { Button A { Hover: "Tint"; } Button B { Style: "Tint"; FontSize: 22; } } })");
        check(shared && !edit_style(**shared, 3, StyleEdit::Promote, "Tint") && !(**shared).can_undo(),
              "keep shared interaction references valid");
        auto scoped = UiSourceBuffer::create("style Card { FontSize: 9; } component Main { style Card { FontSize: 10; "
                                             "} Button Btn { Style: \"Card\"; FontSize: 17; } }");
        check(scoped && edit_style(**scoped, 1, StyleEdit::Promote, "Card") &&
                  (**scoped).text().starts_with("style Card { FontSize: 9; }") &&
                  !(**scoped).text().contains("FontSize: 10;"),
              "local style shadows global");
        auto locked = UiSourceBuffer::create(
            "style Card { FontSize: model.size; } component Main { Button B { Style: \"Card\"; FontSize: 16; } }");
        check(locked && !edit_style(**locked, 1, StyleEdit::Promote, "Card") && !(**locked).can_undo(),
              "protect style expression");
    }
    {
        auto tree = UiSourceBuffer::create(R"(component Main {
 Panel Root {
  Panel Left { Button A { Text: "Keep"; } TextBlock {} }
  Panel Right { Button B {} }
  TextBox C {}
 }
})");
        if (!tree || !(**tree).snapshot())
        {
            return 1;
        }
        auto      &canvas = **tree;
        const auto before = canvas.text();
        check(!move_tree_nodes(canvas, canvas.revision(), {2}, 3, TreeDrop::Inside) && canvas.text() == before,
              "reject cycles");
        auto group = move_tree_nodes(canvas, canvas.revision(), {7, 3, 4}, 6, TreeDrop::Before);
        check(group && *group == std::vector<size_t>({4, 5, 6}) && canvas.snapshot()->nodes.at(3).name == "A" &&
                  canvas.snapshot()->nodes.at(4).name.empty() && canvas.snapshot()->nodes.at(5).name == "C" &&
                  canvas.snapshot()->nodes.at(6).name == "B",
              "mixed parent drop keeps anonymous nodes and document order");
        auto back = move_tree_nodes(canvas, canvas.revision(), {4, 5, 6}, 2, TreeDrop::Inside);
        check(back && *back == std::vector<size_t>({3, 4, 5}) && canvas.snapshot()->nodes.at(2).parent == 2 &&
                  canvas.snapshot()->nodes.at(4).name == "C",
              "move back across earlier container");
        auto nested = move_tree_nodes(canvas, canvas.revision(), {2, 3}, 6, TreeDrop::After);
        check(nested && *nested == std::vector<size_t>({4}) && canvas.snapshot()->nodes.at(3).name == "Left" &&
                  canvas.text().contains("Keep"),
              "same-parent reorder merges descendants");
    }
    {
        auto page = UiSourceBuffer::create(R"(component Main { Canvas Root {
            Panel A { Canvas.X: 10; Canvas.Y: 30; }
            Panel B { Canvas.X: 62; Canvas.Y: 45; Margin: 4; }
            Panel C { Canvas.X: 160; Canvas.Y: 92; }
        } })");
        if (!page || !(**page).snapshot())
        {
            return 1;
        }
        auto                   &doc      = **page;
        auto                    original = doc.text();
        std::vector<CanvasItem> items {
            {4, {160, 92, 70, 45}, {160, 92}},
            {2, {10, 30, 50, 32},  {10, 30} },
            {3, {66, 49, 40, 30},  {62, 45} }
        };
        using A = CanvasArrange;
        check(arrange_canvas(doc, doc.revision(), items, true, A::Distribute) && doc.text().contains("Canvas.X: 86;") &&
                  doc.undo() && doc.text() == original,
              "distribute measured widths, subtract margin and undo");
        check(arrange_canvas(doc, doc.revision(), items, false, A::Center) && doc.text().contains("Canvas.Y: 98.5;") &&
                  doc.text().contains("Canvas.Y: 95.5;") && doc.undo() && doc.text() == original,
              "vertical center fractional");
        check(arrange_canvas(doc, doc.revision(), items, true, A::End) && doc.text().contains("Canvas.X: 180;") &&
                  doc.text().contains("Canvas.X: 186;") && doc.undo() && doc.text() == original,
              "right aligned");
        std::swap(items[0], items[1]);
        check(!arrange_canvas(doc, doc.revision(), items, true, A::End) && doc.text() == original,
              "reject negative coordinates");
        items[0].bounds.width = 140;
        check(!arrange_canvas(doc, doc.revision(), items, true, A::Distribute) && doc.text() == original,
              "reject negative gap");
        auto bound = UiSourceBuffer::create(
            "component Main { Canvas Root { Panel A {} Panel B { Canvas.X: model.x; } Panel C {} } }");
        check(bound && !arrange_canvas(**bound, bound->get()->revision(), items, true, A::Start) &&
                  !(**bound).can_undo(),
              "protect bound position and roll back siblings");
    }
    auto multi = UiSourceBuffer::create(R"(style Shared { FontSize: 18; }
component Main { Panel {
    Button A { Width: 90; Style: "Shared"; Text: "A"; }
    TextBlock B { Width: 130; FontSize: 16; Text: model.name; }
} })");
    if (!multi)
    {
        return 1;
    }
    auto            &sheet   = **multi;
    const auto       initial = sheet.text();
    constexpr size_t pair[] {2, 3};
    auto             common   = common_properties(sheet, pair);
    auto             emphasis = UiSourceBuffer::create("component Main { Panel { MinHeight: 0; MinWidth: 15; } }");
    constexpr size_t first_node[] {1};
    auto             values = common_properties(**emphasis, first_node);
    auto             zero   = std::ranges::find(values, "MinHeight", &SelectionProperty::name);
    auto             custom = std::ranges::find(values, "MinWidth", &SelectionProperty::name);
    check(zero != values.end() && !zero->emphasized && custom != values.end() && custom->emphasized,
          "distinguish explicit defaults from modified sizes");
    check(property_label("Width") == "宽度" && property_label("Custom") == "Custom" &&
              common_property_order("Text") < common_property_order("Width") && common_property_order("Other") >= 19,
          "common field ordering and Chinese labels");
    SelectionProperty named_width;
    named_width.name       = "Width";
    named_width.label      = property_label("Width");
    named_width.owner_type = "TextBlock";
    check(named_width.matches("全部", "宽度") && named_width.matches("全部", "textblock.width") &&
              !named_width.matches("样式", "宽度"),
          "Chinese and owner path filtering respects category");
    auto       inline_doc = UiSourceBuffer::create(R"(component Main { TextBlock Heading { Text: "设置"; } })").value();
    const auto inline_before = inline_doc->text();
    check(bool(inline_doc->set_literal(TypeDB::instance().snapshot(), inline_doc->revision(), 1, "Text",
                                       R"("新的\n设置\"标题")")) &&
              inline_doc->text() != inline_before && inline_doc->undo() && inline_doc->text() == inline_before,
          "multiline quoted inline text is one reversible source edit");
    auto expression_doc =
        UiSourceBuffer::create(R"(component Main { TextBlock Heading { Text: model.title; } })").value();
    check(!expression_doc->set_literal(TypeDB::instance().snapshot(), expression_doc->revision(), 1, "Text",
                                       "\"覆盖\"") &&
              !expression_doc->can_undo(),
          "inline text never overwrites an expression");
    auto width = std::ranges::find(common, "Width", &SelectionProperty::name);
    auto size  = std::ranges::find(common, "FontSize", &SelectionProperty::name);
    auto label = std::ranges::find(common, "Text", &SelectionProperty::name);
    check(width != common.end() && width->mixed && width->local == 2 && width->matches("本地", "wIdTH") &&
              !width->matches("样式", "width"),
          "filter common width and mixed local values");
    check(size != common.end() && size->mixed && size->local == 1 && size->matches("样式", "Font"),
          "partial local override");
    check(label != common.end() && label->locked, "expression protected in selection");
    for (str name : {"Foreground", "Margin", "FontFamily", "HorizontalAlignment", "IsEnabled"})
    {
        check(std::ranges::find(common, name, &SelectionProperty::name) != common.end(), name.c_str());
    }
    check(std::ranges::find(common, "Shortcut", &SelectionProperty::name) == common.end(),
          "hide properties specific to one type");
    auto rev = sheet.revision();
    check(!change_literals(sheet, rev, pair, "Width", "-100") &&
              !change_literals(sheet, rev, pair, "Text", "\"replace\"") &&
              !change_literals(sheet, rev, pair, "Text", {}) && sheet.text() == initial && !sheet.can_undo(),
          "invalid edits are atomic");
    check(bool(change_literals(sheet, rev, pair, "Width", "142")) && !change_literals(sheet, rev, pair, "Width", "152"),
          "one transaction and stale rejection");
    check(sheet.text().contains("Width: 142;") && !sheet.text().contains("Width: 130;") && sheet.undo() &&
              sheet.text() == initial,
          "undo batch width");
    check(change_literals(sheet, sheet.revision(), pair, "FontSize", {}) && !sheet.text().contains("FontSize: 16;") &&
              sheet.text().contains("FontSize: 18;") && sheet.undo() && sheet.text() == initial,
          "reset preserves shared style");
    check(change_literals(sheet, sheet.revision(), pair, "FontSize", "22") && sheet.text().contains("FontSize: 22") &&
              sheet.undo() && sheet.text() == initial,
          "add and edit local overrides together");
    check(change_literals(sheet, sheet.revision(), pair, "Margin", "\"8 4\"") && sheet.undo(), "margin preset");
    check(change_literals(sheet, sheet.revision(), pair, "Foreground", "\"#2563eb\"") && sheet.undo(), "color preset");
    check(change_literals(sheet, sheet.revision(), pair, "HorizontalAlignment", "\"Center\"") && sheet.undo(),
          "enum choice");
    check(change_literals(sheet, sheet.revision(), pair, "FontFamily", "\"monospace\"") && sheet.undo(), "font preset");

    auto project = read(fs::canonical(argv[1]), "Main.gui");
    if (!project || project->files.size() != 2)
    {
        return 1;
    }
    const auto    &file     = project->files.front();
    auto          &doc      = *file.session.document();
    auto           original = doc.text();
    DesignSnapshot staged;
    if (!staged.stage(*project))
    {
        return 1;
    }
    auto frozen = staged.freeze(file);
    check(frozen && frozen->source_snapshots().size() == 2, "freeze entry with imported component");
    auto candidate = staged.candidate(file);
    if (!candidate)
    {
        return 1;
    }
    auto &draft = **candidate;
    check(!place_node(draft, 2, {4}, {}), "no cycles");
    auto leaf = UiSourceBuffer::create("component Main { TextBlock T {} }");
    check(leaf && !place_node(**leaf, 0, {1}, "Button"), "no child in a leaf");
    check(draft.text() == original, "rejected moves preserve draft");
    auto moved = place_node(draft, 4, {5, 1}, {});
    check(moved && *moved == 6 && draft.snapshot()->nodes.at(5).parent == 4, "move after imported sibling");
    check(doc.text() == original && !doc.can_undo(), "private until commit");
    auto version = doc.revision();
    check(bool(replace_source(doc, version, draft.text())), "publish");
    check(!replace_source(doc, version, original) && doc.text() == draft.text(), "stale command");
    check(doc.undo() && doc.text() == original && !doc.can_undo(), "single undo");
    check(doc.redo() && doc.text() == draft.text() && doc.undo(), "redo");
    check(!extract(*project, 0, 4, "Caption", staged) && !extract(*project, 0, 4, "../Escape", staged),
          "name conflicts");
    auto plan = extract(*project, 0, 4, "FolderPicker", staged);
    check(plan && plan->changed.starts_with("import \"FolderPicker.gui\";") &&
              plan->definition.contains("Button Choose") && doc.text() == original,
          "preview has no side effects");

    {
        auto tracks = UiSourceBuffer::create(R"(component Main { Grid Matrix {
            ColumnSpec: "100,auto,*"; RowSpec: "*"; // keep track comment
            Button A { Grid.Column: 0; Grid.ColumnSpan: 2; }
            Button B { Grid.Column: 2; }
        } })");
        if (!tracks || !(**tracks).snapshot())
        {
            return 1;
        }
        auto                  &doc    = **tracks;
        auto                   source = doc.text();
        std::vector<GridTrack> next {GridTrack::pixels(100), GridTrack::star()};
        check(!edit_tracks(doc, doc.revision(), 1, true, next, 2) && doc.text() == source, "refuse to orphan a child");
        auto status = edit_tracks(doc, doc.revision(), 1, true, next, 1);
        if (!status)
        {
            std::cerr << status.error().message << '\n';
        }
        check(status && doc.text().contains("Grid.ColumnSpan: 1;") && doc.text().contains("Grid.Column: 1;") &&
                  doc.text().contains("// keep track comment") && doc.undo() && doc.text() == source,
              "delete track maps children and undo");
        check(edit_tracks(doc, doc.revision(), 1, false, {GridTrack::automatic(), GridTrack::star(2)}) &&
                  doc.text().contains("auto,2*"),
              "change row units");
    }
    auto grid = UiSourceBuffer::create("component Main { Grid Root { ColumnSpec: \"*,*\"; RowSpec: \"*,*\"; } }");
    if (!grid)
    {
        return 1;
    }
    auto &g = **grid;
    for (auto [name, item] : {
             std::pair {"数据表格", "GridColumn"},
             {"分页视图", "TabItem"   },
             {"文件菜单", "MenuItem"  }
    })
    {
        auto  fixture    = UiSourceBuffer::create("component Main { Panel Root { } }");
        auto &doc        = **fixture;
        auto  collection = place_node(doc, 0, {1}, name);
        if (!collection)
        {
            std::cerr << name << " " << collection.error().message << '\n';
            return 1;
        }
        auto added = place_node(doc, 0, {*collection}, item);
        if (!added)
        {
            std::cerr << item << " " << added.error().message << '\n';
            return 1;
        }
        check(doc.undo() && doc.undo() && doc.text() == "component Main { Panel Root { } }", "collection undo");
    }
    auto cell = place_node(g, 0,
                           {
                               1,
                               SIZE_MAX,
                               {{"Grid.Column", "1"}, {"Grid.Row", "0"}}
    },
                           "Button");
    check(cell && *cell == 2 && g.text().contains("Grid.Column: 1;"), "grid placement");
    check(place_node(g, 2, {1, SIZE_MAX, {{"Grid.RowSpan", "2"}}}, {}) && g.text().contains("Grid.RowSpan: 2;") &&
              !g.text().contains("Canvas."),
          "grid span");
    auto canvas = UiSourceBuffer::create("component Main { Canvas Root { Button B { MinWidth: 20; MaxWidth: 60; } } }");
    if (!canvas)
    {
        return 1;
    }
    auto &c = **canvas;
    check(place_node(c, 2,
                     {
                         1,
                         SIZE_MAX,
                         {{"Canvas.X", "12"}, {"Canvas.Y", "23"}}
    },
                     {}) &&
              c.text().contains("Canvas.Y: 23;"),
          "absolute layout");
    auto before = c.text();
    check(!place_node(c, 2,
                      {
                          1,
                          SIZE_MAX,
                          {{"MinWidth", "80"}, {"MaxWidth", "60"}}
    },
                      {}) &&
              c.text() == before,
          "invalid layout rolls back");
    auto list = UiSourceBuffer::create("component Main { Row R { Button A {} Button B {} Button C {} } }");
    if (!list)
    {
        return 1;
    }
    check(place_node(**list, 4, {1, 0}, {}) == 2 && (*list)->snapshot()->nodes[1].name == "C", "sibling order");
    check(place_node(**list, 2, {.parent = 1, .slot = 1, .duplicate = true}, {}) == 3 &&
              (*list)->snapshot()->nodes.size() == 5 && (*list)->snapshot()->nodes[1].name == "C" &&
              (*list)->snapshot()->nodes[2].name != "C",
          "drag copy preserves origin and allocates unique name");
    for (auto entry : {"Main.gui", "Good.gui"})
    {
        auto broken = read(fs::canonical(argv[2]), entry);
        if (!broken)
        {
            return 1;
        }
        DesignSnapshot invalid;
        auto           result = invalid.stage(*broken);
        check(!result && result.error().message.contains(str(entry) == "Main.gui" ? "Main.gui:2:8" : "循环导入"),
              "locate failed import");
    }
    check(property_label("MinWidth") == "最小宽度" && property_label("MaxWidth") == "最大宽度" &&
              property_label("Visibility") == "可见性",
          "localized property labels preserve complete constraint names");
    {
        auto project = read(fs::canonical(fs::path(argv[2]).parent_path() / "design-library"), "Main.gui");
        check(bool(project), "load library fixture");
        if (!project)
        {
            return 1;
        }
        const auto entries = design_library(*project);
        auto       card    = std::ranges::find(entries, str("Card"), &LibraryEntry::name);
        check(card != entries.end() && card->references.size() == 1 && card->affected == std::vector<str> {"Main.gui"},
              "library exact component references and affected import pages");
        check(card != entries.end() && card->detail.contains("caption = \"Default\""),
              "library formal parameter fallback");
        size_t styles = 0;
        for (const auto &e : entries)
        {
            if (!e.component && e.name == "SharedStyle")
            {
                ++styles;
                check(e.references.size() == 1, "style references honor lexical shadowing");
            }
        }
        check(styles == 2, "distinct file and component style scopes");
        auto required = std::ranges::find(entries, str("Required"), &LibraryEntry::name);
        check(required != entries.end() && required->required == std::vector<str> {"title"} &&
                  required->slots == std::vector<str> {"actions"},
              "library required inputs and slots");
        DesignSnapshot snapshot;
        check(bool(snapshot.stage(*project)), "stage shared library source");
        auto document = snapshot.candidate(project->files[0]);
        auto inserted =
            insert_library_component(**document, TypeDB::instance().snapshot(), 1, "Main.gui", *required, {});
        check(!inserted, "formal component command rejects missing input");
        const std::pair<str, str> input[] {
            {"title", "\"New\""}
        };
        document = snapshot.candidate(project->files[0]);
        inserted = insert_library_component(**document, TypeDB::instance().snapshot(), 1, "Main.gui", *required, input);
        check(inserted && (*document)->text().contains("content actions"),
              "library insert fills required slot through formal source command");
        check((*document)->text().contains("caption: \"Override\""),
              "library insert preserves existing instance override");
    }
    check(within_visual_region("outside[target]tail", "outside[new target]tail", {8, 14}),
          "visual scope accepts changes inside selection");
    check(!within_visual_region("outside[target]tail", "changed[target]tail", {8, 14}),
          "visual scope rejects prefix change");
    check(!within_visual_region("outside[target]tail", "outside[target]changed", {8, 14}),
          "visual scope rejects suffix change");
    check(!within_visual_region("abc", "new", {0, 10}), "visual scope rejects stale range");
    return failures ? 1 : 0;
}
