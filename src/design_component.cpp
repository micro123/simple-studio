#include "workbench.hpp"
#include "source.hpp"
#include <algorithm>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;

    void Workbench::component_info(bool reset)
    {
        auto &file   = index.files[*active];
        auto  source = file.session.document()->snapshot();
        auto &node   = source->nodes.at(design_node - 1);
        if (reset)
        {
            definition.reset();
            take(component_bar->set_visibility(Visibility::Collapsed));
            take(definition_button->set_enabled(false));
            for (auto &symbol : file.symbols)
            {
                if (symbol.range == node.type_range && symbol.target)
                {
                    definition = symbol.target->file;
                    take(definition_button->set_enabled(true));
                    break;
                }
            }
        }
        if (!definition || (!reset && (component_field->selection().empty() || edit_scope->selection().empty())))
        {
            return;
        }
        auto &part   = index.files[*definition];
        auto  parsed = part.session.document()->snapshot();
        if (!parsed)
        {
            return;
        }
        auto component = std::ranges::find(parsed->components, node.type, &UiSourceComponent::name);
        if (component == parsed->components.end() || component->inputs.empty() || node.dynamic)
        {
            return;
        }
        if (reset)
        {
            LookupSpec options;
            for (const auto &field : component->inputs)
            {
                options.entries.push_back({field.name, field.name, field.name});
            }
            auto key = options.entries.front().stable_key;
            take(component_field->set_options(std::move(options)));
            take(component_field->set_selection({
                {key, key}
            }));
            take(edit_scope->set_selection({
                {"instance", str("instance")}
            }));
        }
        auto &key      = component_field->selection().front().key;
        auto  field    = std::ranges::find(component->inputs, key, &UiSourceInput::name);
        auto  property = std::ranges::find(node.properties, key, &UiSourceProperty::name);
        if (field == component->inputs.end())
        {
            return;
        }
        auto slice = [](const str &text, UiSourceRange r)
        {
            return text.substr(r.begin, r.end - r.begin);
        };
        str  fallback = field->fallback ? slice(parsed->text, *field->fallback) : "";
        str  value    = property == node.properties.end() ? fallback : slice(source->text, property->value);
        bool shared   = edit_scope->selection().front().key == "default";
        take(component_value->set_text(shared ? fallback : value));
        take(component_bar->set_visibility(Visibility::Visible));
        take(design_status->set_text(std::format(
            "{} · {}.{}    默认 {}    {} {}    {}", part.name, node.type, key, field->fallback ? fallback : "必填",
            property == node.properties.end() ? "继承" : "覆盖", value, shared ? "修改共享定义" : "仅当前实例")));
        report = true;
    }

    void Workbench::edit_component()
    {
        if (!definition || !component_bar->visible() || edit_scope->selection().empty() ||
            component_field->selection().empty())
        {
            return;
        }
        auto  key = component_field->selection().front().key;
        str   expression(component_value->buffer().text());
        auto  src   = index.files[*active].session.document()->snapshot();
        auto &node  = src->nodes.at(design_node - 1);
        auto  copy  = take(projection->candidate(index.files[*active]));
        auto  valid = copy->set_component_input(copy->revision(), node.id, key, expression);
        if (!valid)
        {
            note(valid.error().message);
            return;
        }
        if (edit_scope->selection().front().key == "instance")
        {
            commit_design(copy->text(), node.id);
            return;
        }
        auto &part = index.files[*definition];
        if (!part.session.path())
        {
            note("请先保存提取的组件");
            return;
        }
        auto &doc   = *part.session.document();
        auto  snap  = doc.snapshot();
        auto  owner = std::ranges::find(snap->components, node.type, &UiSourceComponent::name);
        if (owner == snap->components.end())
        {
            return;
        }
        auto field = std::ranges::find(owner->inputs, key, &UiSourceInput::name);
        if (field == owner->inputs.end())
        {
            return;
        }
        if (!field->fallback)
        {
            note("必填参数没有默认值，请在定义处显式修改签名");
            return;
        }
        auto text = snap->text;
        text.replace(field->fallback->begin, field->fallback->end - field->fallback->begin, expression);
        auto check = UiDocument::parse(text);
        if (!check)
        {
            note(check.error().message);
            return;
        }
        auto  caller = *active;
        auto  range  = node.type_range;
        auto *from   = tabs.at(caller).editor;
        auto  origin = Jump {
            {caller, range},
            index.files[caller].session.document()->revision(),
            from->buffer().selection(),
            from->text_scroll()
        };
        if (!tabs.contains(*definition))
        {
            open(*definition);
        }
        if (!tabs.contains(*definition))
        {
            return;
        }
        auto result = replace_source(doc, doc.revision(), text);
        if (!result)
        {
            note(result.error().message);
            return;
        }
        take(tabs.at(*definition).editor->synchronize_document());
        if (caller != *definition)
        {
            history.push_back(origin);
        }
        open(*definition, UiSourceRange {field->fallback->begin, field->fallback->begin + expression.size()}, true);
        outline_for(*definition);
        window.invalidate_close_approval();
        design_file.reset();
        edited = true;
    }

    void Workbench::cancel_extract()
    {
        proposed.reset();
        if (!canvas_ready && !mount_message->text().empty())
        {
            take(mount_message->set_visibility(Visibility::Visible));
        }
        take(changes->set_visibility(Visibility::Collapsed));
        take(viewport->set_visibility(Visibility::Visible));
        take(extract_label->set_text("提取"));
        take(extract_name->set_read_only(false));
    }

    void Workbench::extract_node()
    {
        auto &file = index.files[*active];
        if (!proposed)
        {
            if (extraction && !index.files.back().session.path())
            {
                note("请先保存上一笔提取");
                return;
            }
            if (index.files.size() >= 65)
            {
                note("已达到项目文件上限");
                return;
            }
            auto plan = extract(index, *active, design_node, str(extract_name->buffer().text()), *projection);
            if (!plan)
            {
                note(plan.error().message);
                return;
            }
            std::error_code ec;
            if (fs::exists(root / plan->relative, ec) || ec)
            {
                note("目标已存在或无法访问  " + plan->relative);
                return;
            }
            proposed = std::move(*plan);
            take(mount_message->set_visibility(Visibility::Collapsed));
            take(changes->set_text(proposed->diff));
            take(changes->set_visibility(Visibility::Visible));
            take(viewport->set_visibility(Visibility::Collapsed));
            take(extract_label->set_text("确认"));
            take(extract_name->set_read_only(true));
            take(design_status->set_text("预览变更    " + file.name + "  →  " + proposed->relative +
                                         "    确认生成草稿，重选节点取消"));
            report = true;
            return;
        }
        if (proposed->revision != design_revision || proposed->owner != *active ||
            proposed->original != file.session.document()->text())
        {
            cancel_extract();
            note("提取预览已过期");
            return;
        }
        extraction = std::move(proposed);
        cancel_extract();
        commit_design(extraction->changed, design_node);
    }

    // The import is the history marker. The generated counterpart follows undo/redo without touching disk.
    void Workbench::sync_extraction()
    {
        if (!extraction)
        {
            return;
        }
        auto &plan   = *extraction;
        auto  source = index.files[plan.owner].session.document()->snapshot();
        if (!source)
        {
            return;
        }
        auto path     = plan.name + ".gui";
        auto call     = std::ranges::find(source->imports, path, &UiSourceImport::path);
        bool attached = index.files.back().name == plan.relative;
        if (call != source->imports.end() && !attached)
        {
            auto id    = index.files.size();
            auto draft = take(UiSourceBuffer::create(plan.definition, plan.relative));
            index.files.push_back({plan.relative, NativeDesigner::SourceFile(std::move(draft))});
            index.files[plan.owner].imports.emplace(path, Symbol {
                                                              "导入  " + path, call->literal, Position {id, {}}
            });
        }
        if (call == source->imports.end() && attached && !index.files.back().session.path())
        {
            auto id = index.files.size() - 1;
            if (tabs.contains(id))
            {
                remove(id);
            }
            if (tabs.contains(id))
            {
                return;
            }
            index.files.pop_back();
            index.files[plan.owner].imports.erase(path);
        }
    }

    bool Workbench::save_extraction()
    {
        if (!extraction || index.files.back().session.path())
        {
            return false;
        }
        auto &plan = *extraction;
        if (*active != plan.owner && *active != index.files.size() - 1)
        {
            return false;
        }
        if (*active != plan.owner)
        {
            open(plan.owner);
            if (*active != plan.owner)
            {
                return true;
            }
        }
        auto &file  = index.files[plan.owner];
        auto &child = index.files.back();
        auto &doc   = *file.session.document();
        if (!doc.snapshot() || index.imports_changed || window.has_text_composition())
        {
            note("请先修复语法、导入或完成输入");
            return true;
        }
        if (!StudioSource::resolve(root, *file.session.path()))
        {
            note("文件路径已变化    " + file.name + "    保留两份草稿");
            return true;
        }
        auto disk     = read_ui_source_file(*file.session.path());
        auto original = disk ? UiDocument::parse(disk->text) : Result<UiDocument> {std::unexpected(disk.error())};
        if (!original || original->source_snapshot()->digest != tabs.at(plan.owner).baseline)
        {
            note("检测到外部修改    " + file.name + "    保留两份草稿");
            return true;
        }
        auto target = Path {root.native()} / plan.relative;
        auto result = child.session.save(target);
        if (!result.published())
        {
            note("新组件未保存    " + plan.relative + "    " + result.error->message);
            return true;
        }
        if (tabs.contains(index.files.size() - 1))
        {
            take(tabs.at(index.files.size() - 1).editor->set_read_only(false));
        }
        extraction.reset();
        design_file.reset();
        return false;
    }
} // namespace StudioProject
