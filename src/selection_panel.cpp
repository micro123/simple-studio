#include "workbench.hpp"
#include <libsimple/native_gui/source_inspector.hpp>
#include <algorithm>
#include <cmath>
#include <format>

namespace StudioProject
{
    using namespace StudioUi;

    // Presentation only: preserve source identities, write permissions and request semantics.
    class SelectionPresentation final: public IInspectorSource
    {
        std::shared_ptr<IInspectorSource> source;
        std::map<str, size_t>             order;

    public:
        SelectionPresentation(std::shared_ptr<IInspectorSource> value, std::map<str, size_t> ranks)
            : source(std::move(value)), order(std::move(ranks))
        {}

        Status describe(InspectorDescribeRequest r, InspectorCompletion<InspectorTargetDescription> c) override
        {
            return source->describe(std::move(r), std::move(c));
        }

        Status enumerate(InspectorEnumerateRequest r, InspectorCompletion<InspectorEnumerateResult> c) override
        {
            return source->enumerate(std::move(r),
                                     [ranks = order, c = std::move(c)](auto result) mutable
                                     {
                                         if (result)
                                         {
                                             for (auto &field : result->properties)
                                             {
                                                 auto name = property_label(field.name);
                                                 if (name != field.name)
                                                 {
                                                     field.display_name = name + " · " + field.name;
                                                 }
                                                 if (auto it = ranks.find(field.path); it != ranks.end())
                                                 {
                                                     field.order = double(it->second);
                                                 }
                                             }
                                             std::ranges::stable_sort(result->properties, {},
                                                                      &InspectorPropertyDescriptor::order);
                                         }
                                         c(std::move(result));
                                     });
        }

        Status read(InspectorReadRequest r, InspectorCompletion<InspectorReadResult> c) override
        {
            return source->read(std::move(r), std::move(c));
        }

        Status write(InspectorWriteRequest r, InspectorCompletion<InspectorWriteResult> c) override
        {
            return source->write(std::move(r), std::move(c));
        }

        Result<InspectorSourceObservation> observe_current(InspectorSourceObserveOptions o,
                                                           InspectorSourceObserver       c) override
        {
            return source->observe_current(std::move(o), std::move(c));
        }

        void detach() noexcept override
        {
            source->detach();
        }
    };

    void Workbench::step_attribute(bool previous)
    {
        if (!current_design() || window.has_text_composition())
        {
            return;
        }
        const auto path  = properties->focused_path();
        auto       paths = properties->editor_paths();
        if (previous)
        {
            std::ranges::reverse(paths);
        }
        auto row = std::ranges::find(paths, path);
        if (row == paths.end() || ++row == paths.end())
        {
            return;
        }
        if (auto status = properties->finish_edits(); !status)
        {
            note("请先修正当前属性");
            return;
        }
        pending_attribute_focus = *row;
    }

    void Workbench::refresh_attributes()
    {
        attributes = common_properties(*index.files[*active].session.document(), selected);
        filter_attributes();
    }

    void Workbench::filter_attributes()
    {
        auto      query = search_attribute->buffer().text();
        const str group = category->selection().empty() ? "全部" : category->selection().front().key;
        std::ranges::stable_sort(attributes,
                                 [this](const auto &a, const auto &b)
                                 {
                                     if (favorite_properties.contains(a.name) != favorite_properties.contains(b.name))
                                     {
                                         return favorite_properties.contains(a.name);
                                     }
                                     return common_property_order(a.name) < common_property_order(b.name);
                                 });
        attribute_index.reset();
        std::map<str, size_t> ranks;
        std::map<str, str> groups;
        std::set<str>      local;
        for (size_t i = 0; i < attributes.size(); ++i)
        {
            const auto &field = attributes[i];
            if ((group == "常用" && common_property_order(field.name) >= 19 &&
                 !favorite_properties.contains(field.name)) ||
                (group == "收藏" && !favorite_properties.contains(field.name)) ||
                (group == "表达式" && !field.locked) ||
                !field.matches(group == "收藏" || group == "表达式" || group == "常用" ? "全部" : group, query))
            {
                continue;
            }
            if (!attribute_index || field.name == attribute_name)
            {
                attribute_index = i;
            }
            if (field.emphasized)
            {
                local.insert(field.name);
            }
            ranks.emplace(field.name, i);
            groups.emplace(field.name, group == "常用" || group == "收藏" ? group : field.local ? "本地" : field.group);
        }
        if (!attribute_index)
        {
            properties->clear_target();
        }
        else
        {
            auto                           &file = index.files[*active];
            auto                            doc  = std::shared_ptr<UiSourceBuffer>(take(projection->candidate(file)));
            NativeDesigner::SourceSelection selection;
            selection.others.assign(selected.begin() + 1, selected.end());
            selection.include = [&](const str &name)
            {
                return groups.contains(name);
            };
            selection.mixed_label     = "混合值";
            selection.read_only       = !file.session.path();
            selection.read_only_label = "请先保存新组件";
            const auto live           = mounted.contains(design_node) ? mounted.at(design_node) : NodeId {};
            auto       source         = take(NativeDesigner::make_source_inspector(
                doc, TypeDB::instance().snapshot(), design_node,
                [this, doc]
                {
                    if (!current_design())
                    {
                        return;
                    }
                    commit_design(doc->text(), design_node);
                    if (edited)
                    {
                        keep_selection = selected;
                    }
                    note(edited ? std::format("已应用 {} · {} 个控件", attribute_name, selected.size())
                                : "正在验证属性修改");
                },
                [this, live](const UiPropertyInfo &info) -> Result<Any>
                {
                    return canvas_value(live, info);
                },
                false, std::move(selection)));
            properties->set_table_view(
                [groups = std::move(groups)](const str &path)
                {
                    auto it = groups.find(path);
                    return it == groups.end() ? str {} : it->second;
                },
                false, std::move(local), !query.empty(), group == "常用" || group == "收藏");
            take(properties->set_source(std::make_shared<SelectionPresentation>(std::move(source), std::move(ranks)),
                                        {.max_children = 256}));
        }
        str title = "未选中控件";
        if (!selected.empty() && active)
        {
            auto  src  = index.files[*active].session.document()->snapshot();
            auto &node = src->nodes.at(selected.front() - 1);
            title      = selected.size() > 1 ? std::format("{} 个控件 · 公共属性", selected.size())
                         : node.name.empty() ? node.type
                                             : node.name;
        }
        take(selection_label->set_text(title));
        show_attribute();
    }

    void Workbench::show_attribute()
    {
        theme_edit.reset();
        take(resource_thumbnail->set_visibility(Visibility::Collapsed));
        take(resource_thumbnail->set_source(""));
        origin.reset();
        attribute_color->close_palette();
        attribute_color->cancel_edit();
        take(theme_value_row->set_visibility(Visibility::Collapsed));
        take(trace_attribute->set_enabled(false));
        report = true;
        if (!attribute_index)
        {
            take(attribute_label->set_text(attributes.empty() ? "无可编辑的公共属性" : "没有匹配的属性"));
            take(attribute_status->set_text(""));
            take(apply_attribute->set_enabled(false));
            take(reset_attribute->set_enabled(false));
            return;
        }
        const auto &field = attributes[*attribute_index];
        attribute_name    = field.name;
        properties->select_path(attribute_name);
        const bool editable = !field.locked && index.files[*active].session.path();
        take(apply_attribute->set_enabled(editable));
        take(reset_attribute->set_enabled(editable && field.local));
        take(attribute_label->set_text(field.label + " · " +
                                       (field.owner_type.empty() ? field.name : field.owner_type + "." + field.name) +
                                       "   ·   " +
                                       (!editable     ? "只读"
                                        : field.mixed ? "混合值"
                                                      : field.group)));
        show_origin(field);
    }

    void Workbench::show_origin(const SelectionProperty &field)
    {
        const auto src  = index.files[*active].session.document()->snapshot();
        str        info = field.locked ? "表达式或重复声明" : field.local ? "本地声明" : "未声明";
        if (selected.size() > 1)
        {
            take(attribute_status->set_text(std::format("{} / {} 个本地声明", field.local, selected.size())));
            return;
        }
        const auto &node  = src->nodes.at(design_node - 1);
        const auto  local = std::ranges::find(node.properties, field.name, &UiSourceProperty::name);
        if (local != node.properties.end() &&
            std::ranges::count(node.properties, field.name, &UiSourceProperty::name) == 1)
        {
            origin = Position {*active, local->value};
        }

        static constexpr std::array<std::string_view, style_property_count> names {
            "Foreground",  "Background", "BorderColor", "Accent",     "FontSize",
            "BorderWidth", "Cursor",     "FontFamily",  "FontWeight", "FontStyle"};
        const auto property = std::ranges::find(names, std::string_view(field.name));
        if (canvas_ready && mounted.contains(design_node))
        {
            const auto id    = mounted.at(design_node);
            const auto found = std::ranges::find(design_tree.nodes, id, &DiagnosticNode::id);
            if (found == design_tree.nodes.end())
            {
                return;
            }
            const auto &view = *found;
            for (const auto &binding : view.bindings)
            {
                if (binding.property == field.name)
                {
                    info = "绑定";
                }
            }
            if (property != names.end() && std::ranges::count(hit_nodes, design_node,
                                                              [](auto &p)
                                                              {
                                                                  return p.second;
                                                              }) == 1)
            {
                const auto                  slot   = size_t(property - names.begin());
                auto                       &winner = view.style_origins[slot];
                static constexpr std::array layers {"主题", "继承",     "默认",     "自动样式", "命名样式", "本地",
                                                    "条件", "默认交互", "自动交互", "交互",     "诊断"};
                str                         chain;
                for (auto &part : view.style_contributions)
                {
                    if (size_t(part.property) != slot)
                    {
                        continue;
                    }
                    if (!chain.empty())
                    {
                        chain += " → ";
                    }
                    chain += layers.at(size_t(part.origin.layer));
                    if (part.winner)
                    {
                        if (auto color = std::get_if<Color>(&part.value))
                        {
                            chain += " #";
                            for (float c : *color)
                            {
                                chain += std::format("{:02x}", std::lround(c * 255));
                            }
                        }
                        else if (auto number = std::get_if<float>(&part.value))
                        {
                            chain += std::format(" {}", *number);
                        }
                        else if (auto weight = std::get_if<int>(&part.value))
                        {
                            chain += std::format(" {}", *weight);
                        }
                        else if (auto family = std::get_if<str>(&part.value))
                        {
                            chain += " " + *family;
                        }
                    }
                }
                if (!chain.empty())
                {
                    info = info == "绑定" ? "绑定 · " + chain : chain;
                }
                const auto &loc = winner.source;
                if (winner.layer != StyleLayer::Local && loc.line && loc.column)
                {
                    for (size_t i = 0; i < index.files.size(); ++i)
                    {
                        auto &file = index.files[i];
                        if (projection->path(file).to_string() != loc.file)
                        {
                            continue;
                        }
                        auto  &text  = file.session.document()->text();
                        size_t start = 0;
                        for (u32 n = 1; n < loc.line && start != str::npos; ++n)
                        {
                            start = text.find('\n', start);
                            if (start != str::npos)
                            {
                                ++start;
                            }
                        }
                        if (start == str::npos)
                        {
                            break;
                        }
                        auto begin = start + loc.column - 1;
                        if (begin >= text.size() || text.compare(begin, field.name.size(), field.name) != 0)
                        {
                            break;
                        }
                        origin = Position {
                            i,
                            {begin, begin + field.name.size()}
                        };
                        auto count =
                            std::ranges::count_if(design_tree.nodes,
                                                  [&](auto &other)
                                                  {
                                                      const auto &where = other.style_origins[slot].source;
                                                      return other.origin.source_identity && where.line == loc.line &&
                                                             where.column == loc.column && where.file == loc.file;
                                                  });
                        info = std::format("{} 处 · {}", count, info);
                        break;
                    }
                }
            }
        }
        if (canvas_ready && mounted.contains(design_node))
        {
            auto live = canvas_sample(
                {.max_nodes = 4096, .max_depth = 128, .max_bytes = 4 * 1024 * 1024, .root = canvas->id()});
            if (live)
            {
                for (const auto &part : live->nodes)
                {
                    if (part.id == mounted.at(design_node))
                    {
                        for (const auto &binding : part.bindings)
                        {
                            if (binding.property == field.name)
                            {
                                info += std::format(" · 求值 {} 次", binding.state.evaluations);
                                if (binding.last_error)
                                {
                                    info += " · 绑定错误 " + std::to_string(int(*binding.last_error));
                                }
                                if (binding.edit_blocked)
                                {
                                    info += " · 保留草稿";
                                }
                            }
                        }
                    }
                }
            }
        }
        static const std::map<str, str> help {
            {"Padding",            "内距，左、上、右、下（dp）"      },
            {"Margin",             "外距，左、上、右、下（dp）"      },
            {"Gap",                "相邻子项间距（dp）"              },
            {"Width",              "宽度（dp），空值自动"            },
            {"Height",             "高度（dp），空值自动"            },
            {"BackgroundGradient", "方向、起色、终色，用英文逗号分隔"},
            {"ColumnSpec",         "列宽，如 2*[40:120],auto"        },
            {"RowSpec",            "行高，如 auto[24:],*"            },
            {"Options",            "选区属性可逐项管理静态选项"      },
            {"Series",             "选区属性可编辑系列和数值"        },
            {"FontSize",           "字号（dp）"                      },
            {"FontFamily",         "选区属性中可选择常用字体"        },
            {"Glyph",              "图标字形"                        },
            {"Source",             "数据或图片来源"                  },
            {"Background",         "背景色 #RRGGBB 或 #RRGGBBAA"     },
            {"Foreground",         "前景色 #RRGGBB 或 #RRGGBBAA"     }
        };
        if (auto it = help.find(field.name); it != help.end())
        {
            info += " · " + it->second;
        }
        else if (field.type)
        {
            const auto &type = field.type->name();
            info += " · " + type.substr(type.find_last_of(".:") + 1);
        }
        take(attribute_status->set_text(info));
        take(trace_attribute->set_enabled(origin.has_value()));
    }

    void Workbench::follow_origin()
    {
        if (!current_design() || !origin)
        {
            return;
        }
        auto target = *origin;
        toggle_design();
        open(target.file, target.range, true);
    }

    void Workbench::write_attribute(bool reset)
    {
        auto row = attribute_index;
        if (!current_design() || (!row && !theme_edit) || !index.files[*active].session.path())
        {
            return;
        }
        if (theme_edit)
        {
            if (reset)
            {
                show_attribute();
                return;
            }
            str value = attribute_input->buffer().text();
            if (attribute_color->visible())
            {
                if (!attribute_color->commit_edit() || attribute_color->value().empty())
                {
                    note("颜色无效");
                    return;
                }
                value = "\"" + attribute_color->value() + "\"";
            }
            auto result = save_value(*theme_edit, root, std::move(value));
            if (!result)
            {
                note(result.error().message);
                return;
            }
            note("已保存共享资源    " + theme_edit->caption + "    " + str(attribute_status->text()));
            theme_edit.reset();
            design_file.reset();
            if (preview)
            {
                preview->stale = true;
            }
            return;
        }
        const auto &field = attributes[*row];
        if (field.locked)
        {
            return;
        }
        if (!reset)
        {
            if (auto result = properties->finish_edits(); !result)
            {
                note(result.error().message);
            }
            return;
        }
        auto doc    = take(projection->candidate(index.files[*active]));
        auto status = change_literals(*doc, doc->revision(), selected, field.name, std::nullopt);
        if (!status)
        {
            note("属性值无效    " + status.error().message);
            return;
        }
        commit_design(doc->text(), design_node);
        if (edited)
        {
            keep_selection = selected;
        }
        note(std::format("已重置 {} · {} 个控件", field.name, selected.size()));
    }
} // namespace StudioProject
