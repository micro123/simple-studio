#include "../src/project_properties.hpp"
#include "../src/profile.hpp"
#include "../src/source.hpp"
#include <libsimple/native_gui/ui_document.hpp>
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
    auto check    = [&](bool ok, const char *message)
    {
        if (!ok)
        {
            std::cerr << message << '\n';
            ++failures;
        }
    };
    {
        using namespace StudioProfile;
        auto profile = parse(
            R"({"resources":{"script.canEdit":true},"bindings":{"fields":{"script.Items":{"type":"items","select":"edit"}},"commands":{"edit":["string"]}}})");
        check(bool(profile), "collection selection accepts a text key");
        if (!profile)
        {
            return 1;
        }
        apply_sample(*profile, "readonly");
        check(profile->at("resources").at("script.canEdit") == false, "read-only sample");
        (*profile)["bindings"]["commands"]["edit"] = Json::array();
        check(!parse(profile->dump()), "reject command without key");
        check(!parse(R"({"bindings":{"fields":{"script.rows":{"type":"number","role":"series"}}}})"),
              "reject scalar chart source");
        Json field = {
            {"type", "number"}
        };
        Json values = {
            {"script.value", "12"}
        };
        check(!binding_issue("script.missing", field, values).empty() &&
                  !binding_issue("script.value", field, values).empty(),
              "missing and wrong-type samples");
        values["script.value"] = 12;
        check(binding_issue("script.value", field, values).empty(), "numeric sample");
    }
    {
        using namespace StudioProfile;
        const auto original = Json::parse(
            R"({"sample":{"items":[{"key":"a","title":"Short"},{"key":"b","title":"Other"}]},"resources":{"script.canEdit":true,"script.loading":false,"script.message":"Ready"}})");
        auto scene = original;
        apply_sample(scene, "empty");
        check(scene["sample"]["items"].empty(), "empty sample is genuinely empty");
        scene = original;
        apply_sample(scene, "single");
        check(scene["sample"]["items"].size() == 1, "single sample");
        scene = original;
        apply_sample(scene, "many");
        std::set<str> keys;
        for (const auto &item : scene["sample"]["items"])
        {
            keys.insert(item.at("key").get<str>());
        }
        check(keys.size() == 50, "large sample has stable unique keys");
        scene = original;
        apply_sample(scene, "missing");
        check(scene["sample"]["items"][0] ==
                  Json {
                      {"key", "a"}
        },
              "missing fields preserve instance key");
        scene = original;
        apply_sample(scene, "long");
        check(scene["sample"]["items"][0]["title"].get<str>().size() > 60, "long sample exercises layout");
        scene = original;
        apply_sample(scene, "loading");
        check(scene["resources"]["script.loading"] == true && scene["sample"]["enabled"] == false, "loading mock");
        scene = original;
        apply_sample(scene, "error");
        check(scene["resources"]["script.loading"] == false && !scene["sample"]["error"].get<str>().empty(),
              "failed mock");
        scene                  = original;
        scene["design_sample"] = "readonly";
        apply_sample(scene, "");
        check(scene["resources"]["script.canEdit"] == false && scene["sample"]["enabled"] == false,
              "scene preset applied to both mock roots");
        check(original["sample"]["items"].size() == 2 && original["resources"]["script.canEdit"] == true,
              "samples preserve input business data");
        check(!parse(R"({"design_sample":"unknown"})"), "unknown persisted scenario rejected at boundary");
    }
    {
        auto repeated = read(fs::canonical(argv[2]), "Repeating.gui");
        check(bool(repeated), "repeat fixture parses");
        if (!repeated)
        {
            return 1;
        }
        const auto snapshot = repeated->files.front().session.document()->snapshot();
        const auto node     = std::ranges::find(snapshot->nodes, "Item", &UiSourceNode::name);
        check(node != snapshot->nodes.end() && node->dynamic, "repeat declaration retains template identity");
        if (node == snapshot->nodes.end())
        {
            return 1;
        }
        DiagnosticOrigin origin;
        origin.source.file   = "Repeating.gui";
        origin.source_digest = snapshot->digest;
        origin.source_begin  = node->declaration.begin;
        origin.source_end    = node->declaration.end;
        check(template_origin(*repeated, origin) == Position {0, node->declaration},
              "instance maps to exact template declaration");
        const auto root_node       = std::ranges::find(snapshot->nodes, "Root", &UiSourceNode::name);
        auto       static_origin   = origin;
        static_origin.source_begin = root_node->declaration.begin;
        static_origin.source_end   = root_node->declaration.end;
        check(!template_origin(*repeated, static_origin) &&
                  template_origin(*repeated, static_origin, true) == Position {0, root_node->declaration},
              "only observed repeats enable a static template declaration");
        origin.source_end++;
        check(!template_origin(*repeated, origin), "wrong template range refused");
        origin.source_end--;
        origin.source_digest = "old";
        check(!template_origin(*repeated, origin), "stale instance source refused");
    }
    auto good = read(fs::canonical(argv[1]), "Main.gui");
    if (!good || good->files.size() != 2 || good->files[0].symbols.size() != 4)
    {
        std::cerr << (good ? "unexpected example outline" : good.error().describe()) << '\n';
        return 1;
    }
    const auto &main = good->files[0].symbols;
    check(good->components == 2 && good->problems.empty(), "valid import");
    check(main[0].target == Position {1, {}}, "import opens dependency");
    check(main[2].target && main[2].target == main[3].target && main[2].range != main[3].range, "distinct uses");
    check(main[2].target ==
              Position {
                  1,
                  {10, 17}
    },
          "exact definition range");

    auto &page = *good->files[0].session.document();
    auto &part = *good->files[1].session.document();
    check(part.replace_view(part.revision(), {0, 0}, "", "// draft\n").has_value(), "component draft");
    good->rebuild();
    const auto prefix = page.view().find("caption") + 3;
    check(complete(*good, 0, {prefix, prefix}).candidates.contains("caption"), "complete imported input from draft");
    check(main[3].target ==
              Position {
                  1,
                  {19, 26}
    },
          "definition follows unsaved edit");
    check(page.replace_view(page.revision(), {0, 0}, "", "// page\n").has_value(), "entry draft");
    check(page.dirty() && part.dirty() && page.undo() && !page.dirty() && part.dirty(), "independent undo");
    check(part.undo() && page.redo() && !part.dirty() && page.dirty(), "independent redo");
    page.discard_changes();
    check(page.replace_view(page.revision(), {0, 0}, "", "import \"More.gui\";\n").has_value(), "new import");
    good->rebuild();
    check(good->imports_changed && !main.back().target && !main.front().problem.empty(), "no stale targets");
    page.discard_changes();
    check(part.replace_view(part.revision(), {0, 0}, "", "{").has_value(), "incomplete draft");
    good->rebuild();
    check(!main.back().target && part.error() && good->files[1].symbols.empty(), "drop broken declarations");
    part.discard_changes();
    good->rebuild();
    check(good->problems.empty() && main[3].target ==
                                        Position {
                                            1,
                                            {10, 17}
    },
          "restored declarations");

    auto root = fs::canonical(argv[2]);
    {
        const auto nested = read(root.parent_path(), root.filename() / "Projected.gui");
        check(nested && nested->files.size() >= 2 && nested->files.front().name == "project/Projected.gui" &&
                  nested->files[1].name == "project/Slot.gui",
              "nested page and imported component use the same project keys as preview frames");
    }
    {
        // A subtree may contain only the control projected into an imported component.
        const auto entry    = root / "Projected.gui";
        auto       document = UiDocument::load(Path {entry.native()});
        if (!document)
        {
            return 1;
        }
        auto frozen = document->freeze_imports();
        if (!frozen || frozen->dependency_digest().empty())
        {
            return 1;
        }
        auto snapshot = frozen->source_snapshot();
        auto output   = std::ranges::find(snapshot->nodes, "Output", &UiSourceNode::name);
        if (output == snapshot->nodes.end())
        {
            return 1;
        }
        InspectionTree branch;
        auto          &node   = branch.nodes.emplace_back();
        node.id               = 7;
        node.name             = output->name;
        node.type             = "Simple.NativeGui.ComboBox";
        node.source.file      = snapshot->file;
        auto &ref             = node.declaration;
        ref.component         = "Section";
        ref.digest            = snapshot->digest;
        ref.dependency_digest = frozen->dependency_digest();
        ref.begin             = output->declaration.begin;
        ref.end               = output->declaration.end;
        auto located          = StudioSource::locate_import(root, branch, node, entry);
        check(located && located->file == "Projected.gui" && located->type == output->type_range &&
                  located->definition.contains("Slot.gui"),
              "projected declaration in a focused sample");
        ref.component = "OtherSection";
        check(!StudioSource::locate_import(root, branch, node, entry),
              "unrelated component cannot claim a projected node");
        ref.component = "Section";
        check(!StudioSource::locate_import(root, branch, node, root / "Slot.gui"), "different project entry rejected");
        ref.digest.clear();
        check(!StudioSource::locate_import(root, branch, node, entry), "missing declaration digest rejected");
    }
    auto issues = read(root, "Main.gui");
    if (!issues || issues->files.size() != 3 || issues->files[0].symbols.size() != 10)
    {
        std::cerr << (issues ? "unexpected partial outline" : issues.error().describe()) << '\n';
        return 1;
    }
    const auto &symbols = issues->files[0].symbols;
    check(issues->problems.size() == 8 && issues->problems.front() == Position {0, symbols[1].range},
          "missing, invalid, outside, cycle, duplicate definitions and use, unknown");
    check(symbols[0].target == symbols[5].target && symbols[0].target.has_value(), "reuse imported file");
    check(!symbols[1].problem.empty() && !symbols[2].problem.empty() && !symbols[4].target, "bad imports");
    check(!issues->files[1].symbols[0].problem.empty(), "cycle location");
    check(!symbols[7].target && !symbols[7].problem.empty(), "ambiguous reference");
    check(symbols[8].target == Position {1, issues->files[1].symbols.back().range}, "conditional reference");
    check(!symbols[9].problem.empty(), "unregistered control");
    // The sibling defines Shared too, but it is not imported by Good.gui.
    auto &branch = *issues->files[1].session.document();
    check(branch
              .replace_view(branch.revision(), {branch.view().size(), branch.view().size()}, "",
                            "\ncomponent LocalUse { Shared {} }\n")
              .has_value(),
          "sibling draft");
    issues->rebuild();
    const auto &local = issues->files[1].symbols.back();
    check(local.target && local.target->file == 1, "ignore same name outside the branch");
    branch.discard_changes();
    issues->project_controls.insert("ProjectControl");
    issues->rebuild();
    check(symbols[9].problem.empty() && !symbols[9].target && issues->problems.size() == 7,
          "host confirms project control without changing component definitions");
    check(!read(root, "../Outside.gui") && !read(root, root / "Main.gui"), "entry boundary");
    auto unicode = read(root, "Unicode.gui");
    check(unicode && unicode->problems.empty() && unicode->files.size() == 2 && unicode->files[1].name == "部件.gui",
          "escaped UTF-8 import");
    check(inspect(*issues).incomplete, "missing imports leave a partial reference list");
    const auto ledger = fs::canonical(argv[1]).parent_path() / "ledger";
    auto       books  = read(ledger, "Main.gui");
    if (!books)
    {
        return 1;
    }
    auto rows   = inspect(*books).rows;
    auto shared = std::ranges::find(rows, "accent", &StudioProject::Field::key);
    if (shared == rows.end())
    {
        return 1;
    }
    auto light = lookup(*books, *shared, ledger, false);
    auto night = lookup(*books, *shared, ledger, true);
    check(light && night && !light->writable && !night->writable && light->text == R"("#2154ae")" &&
              night->text == R"("#3264ba")",
          "resolve both theme groups from source");
    const auto monitor = fs::canonical(argv[1]).parent_path() / "properties";
    auto       project = read(monitor, "Main.gui");
    if (!project)
    {
        return 1;
    }
    auto fields = inspect(*project);
    check(fields.rows.size() > 5 && fields.rows[0].kind == Kind::Control && fields.rows[0].title == "Dashboard" &&
              fields.rows[1].title == "Flex" && fields.rows[4].title == "Background" &&
              fields.rows[5].kind == Kind::Resource && fields.rows[5].node == fields.rows[0].node,
          "control, property and binding hierarchy");
    check(!fields.incomplete && std::ranges::count(fields.rows, "accent", &StudioProject::Field::key) == 2,
          "shared resource");
    check(std::ranges::count(fields.rows, "model.value", &StudioProject::Field::key) == 2,
          "model inside a message and slider");
    check(std::ranges::count(fields.rows, Kind::Translation, &StudioProject::Field::kind) == 3, "original messages");
    auto text   = std::ranges::find(fields.rows, Kind::Translation, &StudioProject::Field::kind);
    auto gap    = std::ranges::find(fields.rows, "Panel.Gap", &StudioProject::Field::key);
    auto accent = std::ranges::find(fields.rows, "accent", &StudioProject::Field::key);
    if (text == fields.rows.end() || gap == fields.rows.end() || accent == fields.rows.end())
    {
        return 1;
    }
    auto message = lookup(*project, *text, monitor);
    check(message && !message->writable && message->text.starts_with("tr_30d4566d") &&
              message->location.contains("studio.monitor.json:"),
          "translation identity and location");
    auto resource = lookup(*project, *accent, monitor);
    check(resource && resource->writable && resource->text == "\"#007e75\"", "locate the scalar in the profile");
    auto &buffer  = *project->files.front().session.document();
    auto  before  = buffer.text();
    auto  version = buffer.revision();
    check(!edit_property(buffer, version, *gap, "8; Width: 70") && !buffer.dirty(), "reject statement injection");
    check(edit_property(buffer, version, *gap, "8") && buffer.text().contains("Gap: 8;"), "apply typed value");
    check(!edit_property(buffer, version, *gap, "9") && buffer.undo() && buffer.text() == before,
          "stale edit and undo");
    check(edit_property(buffer, buffer.revision(), *gap, "model.value").has_value(), "change binding");
    check(std::ranges::count(inspect(*project).rows, "model.value", &StudioProject::Field::key) == 3 && buffer.undo(),
          "draft references");
    const str typed = R"gui(component Edit { TextBlock Heading {
        // keep this note
        FontSize: "large";
        Text: model.name;
        Wrap: true;
    } })gui";
    check(buffer.replace_view(buffer.revision(), {0, buffer.view().size()}, buffer.view(), typed).has_value(),
          "type diagnostic fixture");
    project->rebuild();
    const auto bad = typed.find("\"large\"");
    check(std::ranges::find(project->problems,
                            Position {
                                0,
                                {bad, bad + 7}
    }) != project->problems.end(),
          "invalid literal diagnostic selects the actual bytes");
    auto at     = typed.find("FontSize") + 4;
    auto choice = complete(*project, 0, {at, at});
    check(choice.prefix == "Font" && choice.candidates.contains("FontSize") &&
              choice.range == UiSourceRange {at - 4, at + 4},
          "prefix matches current property and replaces the entire token");
    auto comment = typed.find("this note");
    check(complete(*project, 0, {comment, comment}).candidates.empty(), "no completion inside comments");
    auto fields_for_edit = inspect(*project);
    auto size_field      = std::ranges::find(fields_for_edit.rows, "TextBlock.FontSize", &StudioProject::Field::key);
    if (size_field == fields_for_edit.rows.end())
    {
        return 1;
    }
    auto fixed = typed;
    fixed.replace(bad, 7, "22");
    check(edit_property(buffer, buffer.revision(), *size_field, "22").has_value() && buffer.text() == fixed,
          "correction preserves comments and neighboring binding");
    project->rebuild();
    check(std::ranges::none_of(project->problems,
                               [](Position p)
                               {
                                   return p.file == 0;
                               }) &&
              !buffer.replace_view(choice.revision, choice.range, "FontSize", "FontWeight") && buffer.undo() &&
              buffer.text() == typed,
          "stale suggestion rejected, undo exact bytes");
    const str grammar = R"gui(component Test { TextBlock {
        Text: trn("{0} item", "{0} items", model.count);
        Foreground: resource(/* key */ "a\u0063cent");
        // Text: resource("ignore");
    } })gui";
    check(buffer.replace_view(buffer.revision(), {0, buffer.view().size()}, buffer.view(), grammar).has_value(),
          "grammar fixture");
    auto draft = inspect(*project);
    check(std::ranges::count(draft.rows, "accent", &StudioProject::Field::key) == 2 &&
              std::ranges::count(draft.rows, "ignore", &StudioProject::Field::key) == 0 &&
              std::ranges::any_of(draft.rows,
                                  [](auto &row)
                                  {
                                      return row.message && row.message->plural == "{0} items";
                                  }),
          "plural, escapes and comments");
    return failures != 0;
}
