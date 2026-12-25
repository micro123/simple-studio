#include "../src/design_model.hpp"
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

    auto grid = UiSourceBuffer::create("component Main { Grid Root { ColumnSpec: \"*,*\"; RowSpec: \"*,*\"; } }");
    if (!grid)
    {
        return 1;
    }
    auto &g    = **grid;
    auto  cell = place_node(g, 0,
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
    return failures ? 1 : 0;
}
