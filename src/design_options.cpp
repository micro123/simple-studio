#include "workbench.hpp"
#include "canvas_protocol.hpp"
#include "profile.hpp"
#include <algorithm>
#include <format>

namespace StudioProject
{
    using namespace StudioUi;
    using StudioProfile::Json;
    namespace fs = std::filesystem;

    void Workbench::design_options(Options kind, str query)
    {
        design_options_layout.disconnect();
        const bool theme = kind == Options::Theme, events = kind == Options::Event;
        if (!current_design() || !design_node)
        {
            return;
        }
        if (kind == Options::Properties && designing && canvas_ready && native_canvas->visible())
        {
            auto sampled = window.inspect({.root = native_canvas->id()});
            if (sampled && !sampled->nodes.empty() && !sampled->nodes.front().has_layout)
            {
                const auto file       = active;
                const auto revision   = design_revision;
                const auto selection  = selected;
                design_options_layout = take(window.presented.connect(
                    [this, file, revision, selection, query = std::move(query)](const FrameStatistics &)
                    {
                        design_options_layout.disconnect();
                        pending.push_back(
                            [this, file, revision, selection, query]
                            {
                                if (closing || exiting || suggestions->is_open() || !current_design() ||
                                    active != file || design_revision != revision || selected != selection ||
                                    !designing || !canvas_ready || !native_canvas->visible())
                                {
                                    return;
                                }
                                auto sample = window.inspect({.root = native_canvas->id()});
                                if (!sample || sample->nodes.empty() || !sample->nodes.front().has_layout)
                                {
                                    note("等待画布布局完成后，请重新打开选区属性操作");
                                    return;
                                }
                                design_options(Options::Properties, query);
                            });
                    }));
                window.request_redraw();
                return;
            }
        }
        auto loaded = StudioProfile::read(root, entry);
        if (!loaded)
        {
            note(loaded.error().message);
            return;
        }
        auto                              &config = *loaded;
        std::vector<PaletteCommand>        options;
        std::vector<std::function<void()>> actions;
        auto                               add = [&](str title, str detail, std::function<void()> action = {})
        {
            if (actions.size() == 4096 || title.size() > 4096 || detail.size() > 4096)
            {
                return;
            }
            options.push_back({std::to_string(actions.size()), std::move(title), std::move(detail), bool(action)});
            actions.push_back(std::move(action));
        };
        auto title = theme ? str("主题与资源") : events ? str("事件") : str("数据绑定");

        if (kind == Options::StateStyle)
        {
            const str property  = std::exchange(query, {});
            title               = "交互样式    ·    " + property;
            const auto  source  = index.files[*active].session.document()->snapshot();
            const auto &control = source->nodes.at(design_node - 1);
            const auto  current = std::ranges::find(control.properties, property, &UiSourceProperty::name);
            const auto  change  = [this, property](const str &name)
            {
                auto doc = take(projection->candidate(index.files[*active]));
                if (auto result = edit_style(*doc, design_node, name.empty() ? StyleEdit::Detach : StyleEdit::Apply,
                                             name, property);
                    !result)
                {
                    note(result.error().message);
                    return;
                }
                commit_design(doc->text(), design_node);
                note(property + (name.empty() ? "    已解除关联" : "    已关联    " + name));
            };
            if (current != control.properties.end())
            {
                add("解除交互样式",
                    property + "    " +
                        source->text.substr(current->value.begin, current->value.end - current->value.begin),
                    [change]
                    {
                        change({});
                    });
            }
            for (const auto &rule : source->styles)
            {
                if (!rule.ambiguous && resolve_style(*source, control, rule.name) == &rule)
                {
                    add("关联    " + rule.name, rule.component.empty() ? "文件" : rule.component,
                        [change, name = rule.name]
                        {
                            change(name);
                        });
                }
            }
            if (options.empty())
            {
                note("请先在本文件定义颜色样式");
                return;
            }
        }
        else if (kind == Options::Data)
        {
            title         = "设计数据    ·    仅用于预览";
            auto scenario = [&](str key, str label)
            {
                add(label, key == sample_mode ? "当前场景" : "应用到画布及下次按画布预览",
                    [this, key, label]
                    {
                        sample_mode = key;
                        design_file.reset();
                        note(label);
                    });
            };
            scenario("", "恢复项目样本");
            if (config.contains("sample") && config["sample"].contains("items"))
            {
                scenario("empty", "空列表");
                scenario("single", "单条记录");
                scenario("missing", "缺字段 · 保留稳定键");
                if (!config["sample"]["items"].empty())
                {
                    scenario("long", "超长文本");
                    scenario("many", "滚动列表 50 行");
                }
            }
            add("编辑模型字段和动作", "打开项目与源码工具，应用后按 F5 重读",
                [this]
                {
                    project_center();
                });
            for (const auto &[name, tool] : data_tools)
            {
                add("拖放    " + name, tool.type + " · 选中后用左侧“拖入画布”或“添加”",
                    [this, name]
                    {
                        take(toolbox->set_selection({
                            {name, name}
                        }));
                        note("已选工具    " + name + "    拖入画布或添加");
                    });
            }
            if (config.contains("languages"))
            {
                for (auto &[language, _] : config.at("languages").items())
                {
                    add("切换语言    " + language, "应用到画布和预览",
                        [this, language]
                        {
                            preview_language = language;
                            design_file.reset();
                            note("预览语言    " + language);
                        });
                }
            }
            StudioProfile::apply_sample(config, sample_mode);
            auto resolved =
                StudioProfile::resources(root, config, preview_language.value_or(config.value("language", str("en"))),
                                         preview_dark.value_or(config.value("dark", dark)));
            if (!resolved)
            {
                note(resolved.error().message);
                return;
            }
            auto &values = *resolved;
            if (values.contains("script.canEdit"))
            {
                scenario("readonly", "只读权限");
            }
            if (values.contains("script.loading"))
            {
                scenario("loading", "加载中");
            }
            if (values.contains("script.message"))
            {
                scenario("error", "读取失败");
            }
            auto schema   = config.value("bindings", Json::object());
            auto generate = [this](str type, str name, str target, str handler = {})
            {
                auto             doc   = take(projection->candidate(index.files[*active]));
                auto             types = TypeDB::instance().snapshot();
                UiSourceTemplate spec {type};
                if (type == "Button")
                {
                    spec.properties.emplace_back("Text", Json(name).dump());
                }
                auto id = doc->insert_template(types, doc->revision(), design_node, spec);
                if (!id)
                {
                    note(id.error().message);
                    return;
                }
                auto result = type == "Button"
                                  ? doc->set_event(types, doc->revision(), *id, "Click", target)
                                  : doc->set_expression(types, doc->revision(), *id,
                                                        type == "CheckBox" ? "IsChecked" : "Text", target, true);
                if (result && !handler.empty())
                {
                    result = doc->set_event(types, doc->revision(), *id, "Changed", handler);
                }
                if (!result)
                {
                    note(result.error().message);
                    return;
                }
                commit_design(doc->text(), *id);
            };
            for (auto &[name, field] : schema["fields"].items())
            {
                if (auto reason = StudioProfile::binding_issue(name, field, values); !reason.empty())
                {
                    add("字段异常    " + name, reason);
                    continue;
                }
                str detail = field.value("type", "") + "    " + field.value("constraint", "") +
                             (values.contains(name) ? "    " + values[name].dump() : "");
                if (field.at("type") == "items")
                {
                    const auto rows = config.value("sample", Json::object()).value("items", Json::array());
                    add("集合    " + name,
                        std::format("{} 项 · 选择命令 {}", rows.size(), field.value("select", "未指定")));
                    for (const auto &item : rows)
                    {
                        add("集合项    " + name + "    " + item.value("key", ""), item.value("title", ""));
                    }
                    continue;
                }
                const auto role = field.value("role", "");
                add((role == "selection" ? "选择项    "
                     : role == "series"  ? "图表系列    "
                                         : "字段    ") +
                        name,
                    detail,
                    [this, name]
                    {
                        design_options(Options::Bind, name);
                    });
                const auto type = field.value("type", "");
                if (type == "string" || type == "number" || type == "bool")
                {
                    str control = type == "bool" ? "CheckBox" : "TextBlock";
                    add("生成显示    " + name, control + " · 单向绑定",
                        [generate, control, name]
                        {
                            generate(control, name, name);
                        });
                    auto setter = field.value("setter", "");
                    if (type == "string" && field.value("writable", false) && !setter.empty() &&
                        schema["commands"].contains(setter) && schema["commands"][setter] == Json::array({"string"}))
                    {
                        add("生成输入    " + name, "TextBox · Changed → " + setter,
                            [generate, name, setter, root = schema.value("root", str("script"))]
                            {
                                generate("TextBox", name, name, root + "." + setter + "(arg0)");
                            });
                    }
                }
            }
            for (auto &[name, args] : schema["commands"].items())
            {
                add("动作    " + name, args.dump(),
                    [this, name]
                    {
                        design_options(Options::Event, name);
                    });
                if (args.empty())
                {
                    add("生成按钮    " + name, "Button · Click",
                        [generate, name, root = schema.value("root", str("script"))]
                        {
                            generate("Button", name, root + "." + name + "()");
                        });
                }
            }
        }
        else if (kind == Options::Properties)
        {
            title = "选区属性    ·    " + attribute_name;
            if (attribute_index)
            {
                const auto &field = attributes[*attribute_index];
                add(favorite_properties.contains(field.name) ? "取消收藏属性" : "收藏属性", field.name,
                    [this, name = field.name]
                    {
                        if (!favorite_properties.erase(name))
                        {
                            favorite_properties.insert(name);
                        }
                        filter_attributes();
                        note("已更新收藏    " + name);
                    });
                if (field.local && !field.locked && !field.mixed)
                {
                    add("复制当前属性", field.name + "  " + field.literal,
                        [this, field]
                        {
                            copied_properties = {
                                {field.name, field.literal}
                            };
                            note("已复制    " + field.name);
                        });
                    add("重置当前属性", field.name,
                        [this]
                        {
                            write_attribute(true);
                        });
                }
            }
            auto &tab = tabs.at(*active);
            if (canvas_ready && std::ranges::all_of(selected,
                                                    [&](size_t id)
                                                    {
                                                        return mounted.contains(id);
                                                    }))
            {
                for (bool hide : {false, true})
                {
                    const auto &marks = hide ? tab.canvas_hidden : tab.canvas_locked;
                    const bool  clear = std::ranges::all_of(selected,
                                                            [&](size_t id)
                                                            {
                                                               return marks.contains(tree_keys.at(id));
                                                            });
                    add(hide ? (clear ? "显示画布选区" : "隐藏画布选区") : (clear ? "解锁画布选区" : "锁定画布选区"),
                        hide ? "保留布局占位，不改变源码" : "禁止画布点选与拖动，仍可从控件树编辑",
                        [this, hide, clear]
                        {
                            auto &view  = tabs.at(*active);
                            auto &items = hide ? view.canvas_hidden : view.canvas_locked;
                            for (auto id : selected)
                            {
                                if (hide && mounted.contains(id))
                                {
                                    canvas_command({
                                        {"op",    "hidden"      },
                                        {"node",  mounted.at(id)},
                                        {"value", !clear        }
                                    });
                                }
                                if (clear)
                                {
                                    items.erase(tree_keys.at(id));
                                }
                                else
                                {
                                    items.insert(tree_keys.at(id));
                                }
                            }
                            keep_selection = selected;
                            design_file.reset();
                            schedule_checkpoint();
                            note(hide ? (clear ? "画布已显示" : "画布已隐藏") : (clear ? "画布已解锁" : "画布已锁定"));
                        });
                }
            }
            if (!tab.canvas_hidden.empty() || !tab.canvas_locked.empty())
            {
                add("恢复全部画布交互", "显示并解锁本文档所有控件",
                    [this]
                    {
                        auto &view = tabs.at(*active);
                        for (const auto &[source, live] : mounted)
                        {
                            if (source < tree_keys.size() && view.canvas_hidden.contains(tree_keys[source]))
                            {
                                canvas_command({
                                    {"op",    "hidden"},
                                    {"node",  live    },
                                    {"value", false   }
                                });
                            }
                        }
                        view.canvas_hidden.clear();
                        view.canvas_locked.clear();
                        keep_selection = selected;
                        design_file.reset();
                        schedule_checkpoint();
                        note("画布已恢复");
                    });
            }
            std::map<str, str> style;
            for (const auto &field : attributes)
            {
                if (field.local && !field.locked && !field.mixed && field.group == "样式")
                {
                    style.emplace(field.name, field.literal);
                }
            }
            if (!style.empty())
            {
                add("复制本地样式", std::format("{} 项静态属性", style.size()),
                    [this, style]
                    {
                        copied_properties = style;
                        note(std::format("已复制 {} 项样式", style.size()));
                    });
            }
            if (selected.size() == 1 && index.files[*active].session.path())
            {
                const auto  source  = index.files[*active].session.document()->snapshot();
                const auto &control = source->nodes.at(design_node - 1);
                const auto &props   = control.properties;
                const auto  types   = TypeDB::instance().snapshot();
                if (auto info = describe_ui_control(types, control.type); info && info->item_type)
                {
                    auto item       = info->item_type->name();
                    item            = item.substr(item.find_last_of(".:") + 1);
                    size_t sequence = 0;
                    for (const auto &child : source->nodes)
                    {
                        if (child.parent != design_node)
                        {
                            continue;
                        }
                        ++sequence;
                        str fields;
                        for (const auto &prop : child.properties)
                        {
                            if (prop.name == "Title" || prop.name == "Header" || prop.name == "Text" ||
                                prop.name == "Component" || prop.name == "Id" || prop.name == "Key" ||
                                prop.name == "Field")
                            {
                                fields += prop.name + " " +
                                          source->text.substr(prop.value.begin, prop.value.end - prop.value.begin) +
                                          "    ";
                            }
                        }
                        add(std::format("编辑第 {} 项    {}  {}", sequence, child.type, child.name), fields,
                            [this, id = child.id]
                            {
                                pick_design(id);
                                window.focus(structure->id());
                                note("在属性表编辑，控件树中可排序或删除");
                            });
                    }
                    if (item == "ItemTemplate")
                    {
                        for (const auto &component : source->components)
                        {
                            if (component.name == control.component)
                            {
                                continue;
                            }
                            for (bool empty : {false, true})
                            {
                                str selector = empty ? "Empty" : "Fallback";
                                add((empty ? "追加空态模板    " : "追加行模板    ") + component.name,
                                    control.type + " · " + selector,
                                    [this, selector, name = component.name]
                                    {
                                        auto       doc   = take(projection->candidate(index.files[*active]));
                                        const auto types = TypeDB::instance().snapshot();
                                        for (const auto &child : doc->snapshot()->nodes)
                                        {
                                            if (child.parent != design_node)
                                            {
                                                continue;
                                            }
                                            auto flag = doc->read_literal(types, doc->revision(), child.id, selector);
                                            if (flag && flag->value<bool>())
                                            {
                                                note("已有同类模板，请编辑现有项");
                                                return;
                                            }
                                        }
                                        auto added = doc->insert_template(
                                            types, doc->revision(), design_node,
                                            {
                                                "ItemTemplate",
                                                {{"Component", Json(name).dump()}, {selector, "true"}}
                                        });
                                        if (!added)
                                        {
                                            note(added.error().message);
                                            return;
                                        }
                                        commit_design(doc->text(), *added);
                                    });
                            }
                        }
                    }
                    else if (sequence < info->item_limit)
                    {
                        add("追加集合项    " + item, std::format("已有 {} 项，最多 {} 项", sequence, info->item_limit),
                            [this, item]
                            {
                                take(toolbox->set_selection({
                                    {item, item}
                                }));
                                change_structure(StructureEdit::Insert);
                            });
                    }
                }
                if (canvas_ready && mounted.contains(design_node) &&
                    std::ranges::count_if(hit_nodes,
                                          [this](auto &entry)
                                          {
                                              return entry.second == design_node;
                                          }) == 1)
                {
                    auto preview =
                        [this, target = mounted.at(design_node),
                         caption = control.type + "  " + control.name](str label, std::optional<VisualState> state)
                    {
                        if (auto result = canvas_visual_state(label.empty() ? 0 : target, state); !result)
                        {
                            note(result.error().message);
                            return;
                        }
                        const auto message = label.empty() ? "设计" : "预演" + label;
                        take(design_status->set_text(message + "    " + caption));
                        note(label.empty() ? "已结束预演" : message + "    仅显示样式");
                    };
                    add("预演普通", "忽略交互状态，仅预演样式",
                        [preview]
                        {
                            preview("普通", {});
                        });
                    add("结束预演", "恢复控件实际状态",
                        [preview]
                        {
                            preview({}, {});
                        });
                    for (auto state : style_states)
                    {
                        if (state.state == VisualState::Selected && control.type != "ToggleButton" &&
                            control.type != "RadioButton" && control.type != "CheckBox" &&
                            control.type != "ToggleSwitch" && control.type != "ToggleSplitButton")
                        {
                            continue;
                        }
                        const auto found = std::ranges::find(props, state.property, &UiSourceProperty::name);
                        const str  detail =
                            str(state.property) + "    " +
                            (found == props.end()
                                 ? "默认样式"
                                 : source->text.substr(found->value.begin, found->value.end - found->value.begin));
                        add(str("预演") + state.label, detail,
                            [preview, state]
                            {
                                preview(state.label, state.state);
                            });
                        add(str("编辑") + state.label + "样式", detail,
                            [this, state]
                            {
                                design_options(Options::StateStyle, state.property);
                            });
                    }
                }
                const auto binding = std::ranges::find(props, "Style", &UiSourceProperty::name);
                const auto change  = [this](StyleEdit action, const str &name)
                {
                    auto doc = take(projection->candidate(index.files[*active]));
                    if (auto result = edit_style(*doc, design_node, action, name); !result)
                    {
                        note(result.error().message);
                        return;
                    }
                    commit_design(doc->text(), design_node);
                    note(action == StyleEdit::Detach  ? "已解除样式关联"
                         : action == StyleEdit::Apply ? "已应用样式    " + name
                                                      : "已更新共享样式    " + name);
                };
                if (binding == props.end() && !style.empty() && !control.dynamic)
                {
                    add("提取共享样式", "将本地外观移入当前文件的新样式",
                        [this]
                        {
                            request_name(true);
                        });
                }
                else if (binding != props.end())
                {
                    add("解除样式关联", "移除 Style，保留本地覆盖",
                        [change]
                        {
                            change(StyleEdit::Detach, {});
                        });
                }
                for (const auto &rule : source->styles)
                {
                    const auto &name = rule.name;
                    if (rule.ambiguous || resolve_style(*source, control, name) != &rule)
                    {
                        continue;
                    }
                    const auto matches = [&](const UiSourceProperty &prop)
                    {
                        return prop.literal &&
                               source->text.substr(prop.value.begin, prop.value.end - prop.value.begin) ==
                                   "\"" + name + "\"";
                    };
                    const auto refers = [&](const UiSourceNode &item)
                    {
                        return std::ranges::any_of(item.properties,
                                                   [&](const UiSourceProperty &prop)
                                                   {
                                                       return matches(prop) &&
                                                              (prop.name == "Style" || is_state_style(prop.name));
                                                   }) &&
                               resolve_style(*source, item, name) == &rule;
                    };
                    const bool used  = binding != props.end() && matches(*binding);
                    const str  scope = rule.component.empty() ? "文件" : rule.component;
                    if (!used)
                    {
                        add("应用样式    " + name, scope + "    保留本地覆盖",
                            [change, name]
                            {
                                change(StyleEdit::Apply, name);
                            });
                    }
                    else if (!style.empty())
                    {
                        add("更新共享样式    " + name, scope + "    将本地外观写入共享定义并移除覆盖",
                            [change, name]
                            {
                                change(StyleEdit::Promote, name);
                            });
                    }
                    add("样式定义    " + name, scope,
                        [this, range = rule.name_range]
                        {
                            toggle_design();
                            open(*active, range, true);
                        });
                    for (const auto &item : source->nodes)
                    {
                        if (refers(item))
                        {
                            add("样式引用    " + name + "    " + item.name, item.component + " · " + item.type,
                                [this, range = item.type_range]
                                {
                                    toggle_design();
                                    open(*active, range, true);
                                });
                        }
                    }
                }
            }
            auto apply = [this](std::vector<std::pair<str, str>> values)
            {
                auto                             doc = take(projection->candidate(index.files[*active]));
                std::vector<UiSourceLiteralEdit> edits;
                for (auto id : selected)
                {
                    edits.push_back({id, values});
                }
                if (auto result = doc->set_node_literals(TypeDB::instance().snapshot(), doc->revision(), edits);
                    !result)
                {
                    note(result.error().message);
                    return;
                }
                commit_design(doc->text(), design_node);
                if (edited)
                {
                    keep_selection = selected;
                }
                note(std::format("应用 {} 项属性到 {} 个控件", values.size(), selected.size()));
            };
            auto editable = [&](const str &name)
            {
                auto field = std::ranges::find(attributes, name, &SelectionProperty::name);
                return field != attributes.end() && !field->locked && index.files[*active].session.path();
            };
            if (editable("BackgroundGradient"))
            {
                for (str axis : {"Horizontal", "Vertical"})
                {
                    add(axis == "Vertical" ? "纵向渐变画刷" : "横向渐变画刷", "BackgroundGradient · 蓝色至青色",
                        [apply, axis]
                        {
                            apply({
                                {"BackgroundGradient", Json(axis + ",#2454a8,#008477").dump()}
                            });
                        });
                }
            }
            if (selected.size() == 1)
            {
                const auto  source = index.files[*active].session.document()->snapshot();
                const auto &type   = source->nodes.at(design_node - 1).type;
                const bool  chart  = type == "CartesianChart";
                const str   key    = chart ? "Series" : "Options";
                if ((chart || type == "ComboBox") && editable(key))
                {
                    const auto &field = *std::ranges::find(attributes, key, &SelectionProperty::name);
                    auto        raw   = field.local ? Json::parse(field.literal, nullptr, false) : Json("[]");
                    auto parsed = raw.is_string() ? Json::parse(raw.get_ref<const str &>(), nullptr, false) : Json {};
                    auto doc    = take(projection->candidate(index.files[*active]));
                    if (parsed.is_array() && (!field.local || doc->read_literal(TypeDB::instance().snapshot(),
                                                                                doc->revision(), design_node, key)))
                    {
                        auto      rows = std::make_shared<const Json>(std::move(parsed));
                        const str noun = chart ? "系列" : "选项";
                        add("追加" + noun, chart ? "折线 · 三个样本" : "稳定键与显示名称",
                            [rows, chart, key, apply]
                            {
                                Json     next = *rows;
                                unsigned n    = 1;
                                while (std::ranges::any_of(next,
                                                           [&](const Json &row)
                                                           {
                                                               return chart ? row[0] == n
                                                                            : row[0] == "item" + std::to_string(n);
                                                           }))
                                {
                                    ++n;
                                }
                                if (chart)
                                {
                                    next.push_back(
                                        Json::array({n, "系列 " + std::to_string(n), "Line",
                                                     n % 2 ? "#d56a18" : "#3478de", Json::array({1, 3, 2})}));
                                }
                                else
                                {
                                    next.push_back(
                                        Json::array({"item" + std::to_string(n), "选项 " + std::to_string(n)}));
                                }
                                apply({
                                    {key, Json(next.dump()).dump()}
                                });
                            });
                        for (size_t i = 0; i < rows->size(); ++i)
                        {
                            const auto &row    = (*rows)[i];
                            auto        prefix = std::format("第 {} {}    ", i + 1, noun);
                            auto        detail = row[0].dump() + "    " + row[1].get<str>();
                            if (chart)
                            {
                                detail += "    " + row[2].get<str>() + "    " + row[3].get<str>();
                            }
                            for (size_t col = chart ? 1 : 0; col < (chart ? 5 : 2); ++col)
                            {
                                if (col == 2)
                                {
                                    continue;
                                }
                                str label = col == 0 ? "稳定键" : col == 1 ? "名称" : col == 3 ? "颜色" : "数值";
                                add(prefix + label, detail,
                                    [this, rows, i, col, key, label]
                                    {
                                        const auto &value = (*rows)[i][col];
                                        auto        text  = value.is_string() ? value.get<str>() : value.dump();
                                        if (col == 4)
                                        {
                                            text = text.substr(1, text.size() - 2);
                                        }
                                        request_text(
                                            col == 4 ? "数值（英文逗号分隔）" : label, text,
                                            [this, rows, i, col, key](UiSourceBuffer &doc, const str &input) -> Status
                                            {
                                                Json next  = *rows;
                                                Json value = col == 4 ? Json::parse("[" + input + "]", nullptr, false)
                                                                      : Json(input);
                                                if (value.is_discarded())
                                                {
                                                    return std::unexpected(Error {ErrorKind::InvalidArgument,
                                                                                  "studio.collection", 0,
                                                                                  "请输入逗号分隔的数值"});
                                                }
                                                next[i][col] = std::move(value);
                                                auto status =
                                                    doc.set_literal(TypeDB::instance().snapshot(), doc.revision(),
                                                                    design_node, key, Json(next.dump()).dump());
                                                if (!status)
                                                {
                                                    status.error().message =
                                                        col == 0 ? "请使用不重复的有效键" : "请检查集合值的格式";
                                                }
                                                return status;
                                            });
                                    });
                            }
                            if (chart)
                            {
                                for (str kind : {"Line", "Area", "Bar", "Scatter", "LineAndScatter"})
                                {
                                    add(prefix + "类型 " + kind, detail,
                                        [rows, i, kind, key, apply]
                                        {
                                            Json next  = *rows;
                                            next[i][2] = kind;
                                            apply({
                                                {key, Json(next.dump()).dump()}
                                            });
                                        });
                                }
                            }
                            if (i)
                            {
                                add(prefix + "上移", detail,
                                    [rows, i, key, apply]
                                    {
                                        Json next = *rows;
                                        std::swap(next[i], next[i - 1]);
                                        apply({
                                            {key, Json(next.dump()).dump()}
                                        });
                                    });
                            }
                            add(prefix + "删除", detail,
                                [rows, i, key, apply]
                                {
                                    Json next = *rows;
                                    next.erase(i);
                                    apply({
                                        {key, Json(next.dump()).dump()}
                                    });
                                });
                        }
                    }
                }
            }
            for (auto &[key, value] : property_history)
            {
                if (editable(key))
                {
                    add("历史    " + key + "    " + value, "复用最近改动的字面量",
                        [apply, key, value]
                        {
                            apply({
                                {key, value}
                            });
                        });
                }
            }
            if (editable("FontSize") && editable("FontWeight"))
            {
                for (auto [title, size, weight] : {
                         std::tuple {"标题",   24, 600},
                         {"副标题", 18, 600},
                         {"正文",   15, 400},
                         {"注释",   12, 400}
                })
                {
                    add(str("字体    ") + title, std::format("{} dp   ·   字重 {}", size, weight),
                        [apply, size, weight]
                        {
                            apply({
                                {"FontSize",   std::to_string(size)  },
                                {"FontWeight", std::to_string(weight)}
                            });
                        });
                }
            }
            if (editable("FontFamily"))
            {
                for (str family : {"Microsoft YaHei UI", "Segoe UI", "Consolas", "sans-serif", "monospace"})
                {
                    add("字体族    " + family, "FontFamily",
                        [apply, family]
                        {
                            apply({
                                {"FontFamily", Json(family).dump()}
                            });
                        });
                }
            }
            if (editable("Glyph"))
            {
                for (str glyph : {"＋", "−", "✓", "×", "←", "→", "↑", "↓", "★", "⚙", "▶", "■"})
                {
                    add("图标    " + glyph, "Glyph",
                        [apply, glyph]
                        {
                            apply({
                                {"Glyph", Json(glyph).dump()}
                            });
                        });
                }
            }
            if (editable("Stretch"))
            {
                for (str mode : {"Uniform", "UniformToFill", "None"})
                {
                    add("图片缩放    " + mode, "Stretch",
                        [apply, mode]
                        {
                            apply({
                                {"Stretch", Json(mode).dump()}
                            });
                        });
                }
            }
            if (editable("Source") && config.contains("theme"))
            {
                auto catalog = StudioProfile::read_theme(root, config["theme"].get<fs::path>());
                if (catalog)
                {
                    for (auto &[key, path] : catalog->at("assets").items())
                    {
                        auto file = path.get<fs::path>();
                        if (!std::set<fs::path> {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".webp"}.contains(
                                file.extension()) ||
                            !StudioProfile::local(root, file))
                        {
                            continue;
                        }
                        add("图片    " + key, path.dump(),
                            [this, key]
                            {
                                auto doc = take(projection->candidate(index.files[*active]));
                                for (auto id : selected)
                                {
                                    auto status =
                                        doc->set_expression(TypeDB::instance().snapshot(), doc->revision(), id,
                                                            "Source", "resource(" + Json(key).dump() + ")", true);
                                    if (!status)
                                    {
                                        note(status.error().message);
                                        return;
                                    }
                                }
                                commit_design(doc->text(), design_node);
                                if (edited)
                                {
                                    keep_selection = selected;
                                }
                            });
                    }
                }
            }
            if (!copied_properties.empty())
            {
                str  names;
                bool allowed = true;
                for (auto &[name, value] : copied_properties)
                {
                    allowed &= editable(name);
                    names += name + " ";
                }
                if (allowed)
                {
                    add("粘贴属性", names,
                        [this, apply]
                        {
                            apply({copied_properties.begin(), copied_properties.end()});
                        });
                }
                else
                {
                    add("无法粘贴属性", "不支持或已有表达式    " + names);
                }
            }
            auto snapshot = index.files[*active].session.document()->snapshot();
            auto parent   = snapshot->nodes.at(design_node - 1).parent;
            if (canvas_ready && mounted.contains(design_node) && index.files[*active].session.path())
            {
                auto live = mounted.at(design_node);
                if (selected.size() > 1 && editable("Width") && editable("Height"))
                {
                    auto tree = canvas_sample({.root = live});
                    if (tree && !tree->nodes.empty())
                    {
                        auto box    = tree->nodes.front().bounds;
                        auto width  = std::format("{:.0f}", box.width / viewport->zoom());
                        auto height = std::format("{:.0f}", box.height / viewport->zoom());
                        add("统一宽度", width + " dp    以主选项为准",
                            [apply, width]
                            {
                                apply({
                                    {"Width", width}
                                });
                            });
                        add("统一高度", height + " dp    以主选项为准",
                            [apply, height]
                            {
                                apply({
                                    {"Height", height}
                                });
                            });
                        add("统一尺寸", width + " × " + height + " dp    以主选项为准",
                            [apply, width, height]
                            {
                                apply({
                                    {"Width",  width },
                                    {"Height", height}
                                });
                            });
                    }
                }
                if (selected.size() > 1 && parent && mounted.contains(parent) &&
                    std::ranges::all_of(selected,
                                        [&](size_t id)
                                        {
                                            return snapshot->nodes[id - 1].parent == parent && mounted.contains(id);
                                        }))
                {
                    auto layout = canvas_layout(mounted.at(parent));
                    if (layout && layout->flow == Flow::Canvas)
                    {
                        std::vector<CanvasItem> items;
                        auto                    tree = canvas_sample(
                            {.max_nodes = 4096, .max_depth = 128, .max_bytes = 4194304, .root = mounted.at(parent)});
                        if (tree && !tree->truncated)
                        {

                            for (auto id : selected)
                            {
                                auto it = std::ranges::find(tree->nodes, mounted.at(id), &DiagnosticNode::id);
                                if (canvas_blocked.contains(id) || it == tree->nodes.end() || !it->has_layout ||
                                    it->visibility != Visibility::Visible ||
                                    std::ranges::count(hit_nodes, id,
                                                       [](auto &pair)
                                                       {
                                                           return pair.second;
                                                       }) != 1)
                                {
                                    break;
                                }
                                auto r     = it->bounds;
                                auto scale = layout->local_scale;
                                items.push_back({
                                    id,
                                    {(r.x - layout->content.x) / scale.x, (r.y - layout->content.y) / scale.y,
                                      r.width / scale.x, r.height / scale.y},
                                    {it->layout.x, it->layout.y}
                                });
                            }
                        }
                        if (items.size() != selected.size())
                        {
                            add("画布对齐和分布不可用", "请选择同一画布中可见且唯一挂载的控件");
                        }
                        else
                        {
                            using A = CanvasArrange;
                            for (auto [label, horizontal, mode] : {
                                     std::tuple {"左对齐",       true,  A::Start     },
                                     {"水平居中对齐", true,  A::Center    },
                                     {"右对齐",       true,  A::End       },
                                     {"顶端对齐",     false, A::Start     },
                                     {"垂直居中对齐", false, A::Center    },
                                     {"底端对齐",     false, A::End       },
                                     {"水平等距分布", true,  A::Distribute},
                                     {"垂直等距分布", false, A::Distribute}
                            })
                            {
                                if (mode == A::Distribute && selected.size() < 3)
                                {
                                    continue;
                                }
                                add(label,
                                    mode == A::Distribute ? "保持两端不动，均分控件间距" : "对齐到主选控件的实际边框",
                                    [this, items, horizontal, mode]
                                    {
                                        auto doc = take(projection->candidate(index.files[*active]));
                                        if (auto result =
                                                arrange_canvas(*doc, doc->revision(), items, horizontal, mode);
                                            !result)
                                        {
                                            note(result.error().message);
                                            return;
                                        }
                                        commit_design(doc->text(), design_node);
                                        if (edited)
                                        {
                                            keep_selection = selected;
                                        }
                                        else
                                        {
                                            note("控件已在目标位置");
                                        }
                                    });
                            }
                        }
                    }
                }
                auto  grid      = canvas_layout(live);
                auto *container = canvas_node(live);
                if (selected.size() == 1 && grid && grid->flow == Flow::Grid && container)
                {
                    for (bool columns : {true, false})
                    {
                        const str   label  = columns ? "列" : "行";
                        auto        spec   = columns ? container->columns : container->rows;
                        const auto &bounds = columns ? grid->columns : grid->rows;
                        if (!editable(columns ? "ColumnSpec" : "RowSpec"))
                        {
                            continue;
                        }
                        auto change = [this, columns](size_t slot, std::optional<GridTrack> track)
                        {
                            auto                  *control = canvas_node(mounted.at(design_node));
                            auto                   current = columns ? control->columns : control->rows;
                            std::vector<GridTrack> next(current.begin(), current.end());
                            std::optional<size_t>  removed;
                            if (!track)
                            {
                                next.erase(next.begin() + slot);
                                removed = slot;
                            }
                            else if (slot == next.size())
                            {
                                next.push_back(*track);
                            }
                            else
                            {
                                next[slot].unit  = track->unit;
                                next[slot].value = track->value;
                            }
                            auto doc = take(projection->candidate(index.files[*active]));
                            auto status =
                                edit_tracks(*doc, doc->revision(), design_node, columns, std::move(next), removed);
                            if (!status)
                            {
                                note(status.error().message);
                                return;
                            }
                            commit_design(doc->text(), design_node);
                        };
                        add("追加" + label, "末尾增加一条比例轨道",
                            [change, n = spec.size()]
                            {
                                change(n, GridTrack::star());
                            });
                        for (size_t i = 0; i < std::min(spec.size(), bounds.size()); ++i)
                        {
                            auto dp     = columns ? bounds[i].width / grid->local_scale.x
                                                  : bounds[i].height / grid->local_scale.y;
                            auto prefix = std::format("第 {} {}    ", i + 1, label);
                            auto detail = std::format(
                                "实际 {:.1f} dp    ·    {}", dp,
                                spec[i].unit == GridUnit::Auto
                                    ? str("Auto")
                                    : std::format("{}{}", spec[i].value, spec[i].unit == GridUnit::Star ? "*" : " dp"));
                            if (spec[i].minimum || spec[i].maximum)
                            {
                                detail += std::format("    {}–{} dp", spec[i].minimum,
                                                      spec[i].maximum ? std::format("{}", *spec[i].maximum) : "∞");
                            }
                            add(prefix + "自动", detail,
                                [change, i]
                                {
                                    change(i, GridTrack::automatic());
                                });
                            add(prefix + "固定", detail,
                                [change, i, dp]
                                {
                                    change(i, GridTrack::pixels(dp));
                                });
                            add(prefix + "比例", detail,
                                [change, i]
                                {
                                    change(i, GridTrack::star());
                                });
                            if (spec.size() > 1)
                            {
                                add(prefix + "删除", "后续子项前移，跨轨子项缩短，独占子项需先移走",
                                    [change, i]
                                    {
                                        change(i, {});
                                    });
                            }
                        }
                    }
                }
                if (parent && selected.size() == 1 && mounted.contains(parent))
                {
                    auto layout = canvas_layout(mounted.at(parent));
                    if (layout && layout->flow == Flow::Grid)
                    {
                        const auto &cell   = canvas_node(live)->view.layout;
                        auto        column = cell.column.value_or(0), row = cell.row.value_or(0);
                        if (cell.column && column + cell.column_span < layout->columns.size())
                        {
                            add("向右合并单元格", "增加一列跨度，保留相邻控件",
                                [apply, n = cell.column_span + 1]
                                {
                                    apply({
                                        {"Grid.ColumnSpan", std::to_string(n)}
                                    });
                                });
                        }
                        if (cell.row && row + cell.row_span < layout->rows.size())
                        {
                            add("向下合并单元格", "增加一行跨度，保留相邻控件",
                                [apply, n = cell.row_span + 1]
                                {
                                    apply({
                                        {"Grid.RowSpan", std::to_string(n)}
                                    });
                                });
                        }
                        if (cell.column_span > 1 || cell.row_span > 1)
                        {
                            add("拆分单元格", "恢复为一行一列",
                                [apply]
                                {
                                    apply({
                                        {"Grid.ColumnSpan", "1"},
                                        {"Grid.RowSpan",    "1"}
                                    });
                                });
                        }
                    }
                }
            }
            if (parent && editable("Flex") &&
                std::ranges::all_of(selected,
                                    [&](auto id)
                                    {
                                        return snapshot->nodes[id - 1].parent == parent;
                                    }))
            {
                auto &type = snapshot->nodes[parent - 1].type;
                if (type == "Row" || type == "Panel")
                {
                    for (int n : {0, 1, 2, 3, 4})
                    {
                        add(n ? std::format("弹性权重    {}", n) : str("按内容布局"),
                            type == "Row" ? "水平剩余空间 · Flex" : "垂直剩余空间 · Flex",
                            [apply, n]
                            {
                                apply({
                                    {"Flex", std::to_string(n)}
                                });
                            });
                    }
                }
            }
            if (editable("HorizontalAlignment") && editable("VerticalAlignment"))
            {
                for (auto [x, h] : {
                         std::pair {"Start",  "左"},
                         {"Center", "中"},
                         {"End",    "右"}
                })
                {
                    for (auto [y, v] : {
                             std::pair {"Start",  "上"},
                             {"Center", "中"},
                             {"End",    "下"}
                    })
                    {
                        add(str("对齐  ") + v + h, str(x) + " / " + y,
                            [apply, x, y]
                            {
                                apply({
                                    {"HorizontalAlignment", str("\"") + x + "\""},
                                    {"VerticalAlignment",   str("\"") + y + "\""}
                                });
                            });
                    }
                }
            }
        }
        else if (kind == Options::Controls)
        {
            title            = "控件库    ·    选择后添加到当前容器";
            const auto types = TypeDB::instance().snapshot();
            for (auto &[name, preset] : templates)
            {
                auto check = index.files[*active].session.document()->check_insert_child(types, design_revision,
                                                                                         design_node, preset.type);
                if (check)
                {
                    add("模板    " + name, preset.type + " · 点击插入或从工具箱拖入",
                        [this, name]
                        {
                            take(toolbox->set_selection({
                                {name, name}
                            }));
                            change_structure(StructureEdit::Insert);
                        });
                }
            }
            for (auto name : ui_control_names(types))
            {
                name      = name.substr(name.find_last_of(".:") + 1);
                auto info = describe_ui_control(types, name);
                if (!info || !info->creatable)
                {
                    continue;
                }
                auto check = index.files[*active].session.document()->check_insert_child(types, design_revision,
                                                                                         design_node, name);
                if (!check)
                {
                    add(name, check.error().message);
                    continue;
                }
                add(name,
                    info->content_shape == UiContentShape::Sequence ? "布局容器"
                    : info->content_shape == UiContentShape::Single ? "单内容容器"
                                                                    : "控件",
                    [this, name]
                    {
                        take(toolbox->set_selection({
                            {name, name}
                        }));
                        change_structure(StructureEdit::Insert);
                    });
            }
        }
        else if (kind == Options::Components)
        {
            const str instances = std::exchange(query, {});
            title      = instances.empty() ? "项目组件    ·    插入、定义与引用" : "组件实例    ·    " + instances;
            auto &file = index.files[*active];
            auto  src  = file.session.document()->snapshot();
            for (size_t id = 0; id < index.files.size(); ++id)
            {
                if (!index.files[id].page())
                {
                    continue;
                }
                const auto parsed = index.files[id].session.document()->snapshot();
                if (!parsed)
                {
                    continue;
                }
                for (auto &component : parsed->components)
                {
                    const auto &name = component.name;
                    if (!instances.empty() && instances != name)
                    {
                        continue;
                    }
                    const bool       own   = name == src->nodes[design_node - 1].component;
                    size_t           count = 0;
                    std::set<size_t> owners;
                    for (size_t owner = 0; owner < index.files.size(); ++owner)
                    {
                        const auto &caller = index.files[owner];
                        for (const auto &symbol : caller.symbols)
                        {
                            if (symbol.target != Position {id, component.name_range})
                            {
                                continue;
                            }
                            ++count;
                            owners.insert(owner);
                            auto page = caller.session.document()->snapshot();
                            auto node = std::ranges::find(page->nodes, symbol.range, &UiSourceNode::type_range);
                            if (node == page->nodes.end())
                            {
                                continue;
                            }
                            const auto line =
                                1 + std::count(page->text.begin(), page->text.begin() + symbol.range.begin, '\n');
                            add("引用  " + name + "    " + (node->name.empty() ? "匿名" : node->name),
                                std::format("{}  第 {} 行  ·  {}", caller.name, line, node->component),
                                [this, owner, range = symbol.range]
                                {
                                    auto *editor = tabs.at(*active).editor;
                                    history.push_back({
                                        {*active, {}},
                                        design_revision,
                                        editor->buffer().selection(),
                                        editor->text_scroll()
                                    });
                                    open(owner, range, true);
                                    window.focus(structure->id());
                                });
                        }
                    }
                    if (own || !instances.empty())
                    {
                        continue;
                    }
                    str detail = std::format("{}   {} 输入 · {} 事件", index.files[id].name, component.inputs.size(),
                                             component.emissions.size());
                    std::vector<std::pair<str, str>> inputs;
                    for (auto &field : component.inputs)
                    {
                        if (field.fallback)
                        {
                            continue;
                        }
                        str value;
                        for (auto &node : src->nodes)
                        {
                            if (node.type != name)
                            {
                                continue;
                            }
                            auto prop = std::ranges::find(node.properties, field.name, &UiSourceProperty::name);
                            if (prop != node.properties.end() && prop->literal)
                            {
                                value = src->text.substr(prop->value.begin, prop->value.end - prop->value.begin);
                                break;
                            }
                        }
                        if (value.empty())
                        {
                            value = "\"\"";
                        }
                        inputs.emplace_back(field.name, value);
                        detail += "   " + field.name + "=" + value;
                    }
                    detail      = std::format("{} 处引用 · {} 文件 · {} 槽   {}", count, owners.size(),
                                              component.slots.size(), detail);
                    auto insert = [this, name, inputs](bool all)
                    {
                        auto doc      = take(projection->candidate(index.files[*active]));
                        auto inserted = doc->insert_component(TypeDB::instance().snapshot(), doc->revision(),
                                                              design_node, name, inputs, all);
                        if (!inserted)
                        {
                            note(inserted.error().message);
                            return;
                        }
                        commit_design(doc->text(), *inserted);
                    };
                    add("插入  " + name, detail,
                        [insert]
                        {
                            insert(false);
                        });
                    if (!component.slots.empty())
                    {
                        add("填充全部插槽  " + name, detail,
                            [insert]
                            {
                                insert(true);
                            });
                        for (auto &slot : component.slots)
                        {
                            add("插槽  " + name + " · " + slot.name,
                                slot.required ? "必填 · 定位声明" : "可选 · 定位声明",
                                [this, id, range = slot.name_range]
                                {
                                    open(id, range, true);
                                });
                        }
                    }
                    add("定义  " + name, index.files[id].name,
                        [this, id, range = component.name_range]
                        {
                            open(id, range, true);
                        });
                }
            }
        }
        else if (theme)
        {
            auto night = preview_dark.value_or(config.value("dark", dark));
            add(night ? "切换到浅色" : "切换到深色", "仅改变当前画布",
                [this, night]
                {
                    preview_dark = !night;
                    design_file.reset();
                });
            if (settings.host.empty())
            {
                add("交互状态预览", "沿用画布主题和语言，在独立窗口悬停、按下或按 Tab 切换焦点",
                    [this]
                    {
                        start_preview(false, true);
                    });
            }
            if (config.contains("languages"))
            {
                for (auto &[name, dict] : config.at("languages").items())
                {
                    add("语言    " + name, "预览译文",
                        [this, name]
                        {
                            preview_language = name;
                            design_file.reset();
                        });
                }
            }
            auto profile = project_path(fs::path(entry).replace_extension(".preview.json"));
            if (StudioProfile::local(root, fs::u8path(profile)))
            {
                add("预览配置", profile,
                    [this, profile]
                    {
                        open_local(profile);
                    });
            }
            for (size_t id = 0; id < index.files.size(); ++id)
            {
                const auto &file = index.files[id];
                if (!file.page())
                {
                    continue;
                }
                if (auto parsed = file.session.document()->snapshot())
                {
                    for (const auto &component : parsed->components)
                    {
                        add("共享组件    " + component.name, file.name + " · 定位定义",
                            [this, id, range = component.name_range]
                            {
                                toggle_design();
                                open(id, range, true);
                            });
                    }
                }
            }
            for (const auto &field : inspect(index).rows)
            {
                if (field.kind != Kind::Translation)
                {
                    continue;
                }
                auto result = lookup(index, field, root, preview_dark, preview_language, dark);
                add("译文    " + field.title, result ? result->caption : result.error().message,
                    [this, site = field.site]
                    {
                        toggle_design();
                        open(site.file, site.range, true);
                        sync_properties(true);
                    });
            }
            if (config.contains("languages"))
            {
                for (auto &[language, dict] : config.at("languages").items())
                {
                    for (auto &[key, value] : dict.items())
                    {
                        add("译文    " + language + "    " + key, value.dump(),
                            [this, profile]
                            {
                                open_local(profile);
                            });
                    }
                }
            }
            if (config.contains("resources"))
            {
                for (auto &[key, value] : config.at("resources").items())
                {
                    add("页面资源    " + key, value.dump(),
                        [this, profile]
                        {
                            open_local(profile);
                        });
                }
            }
            auto resolved = StudioProfile::resources(
                root, config, preview_language.value_or(config.value("language", str("en"))), night);
            for (size_t id = 0; id < index.files.size(); ++id)
            {
                const auto &file = index.files[id];
                if (!file.page())
                {
                    continue;
                }
                for (auto &use : resource_uses(*file.session.document()))
                {
                    auto prefix = std::string_view(file.session.document()->text()).substr(0, use.call.begin);
                    add((resolved && resolved->contains(use.key) ? "引用    " : "缺失引用    ") + use.key,
                        std::format("{}    第 {} 行", file.name, 1 + std::ranges::count(prefix, '\n')),
                        [this, id, range = use.call]
                        {
                            toggle_design();
                            open(id, range, true);
                        });
                }
            }
            if (config.contains("theme"))
            {
                auto path    = config.at("theme").get<fs::path>();
                auto catalog = StudioProfile::read_theme(root, path);
                if (!catalog)
                {
                    note(catalog.error().message);
                    return;
                }
                add("主题文件", project_path(path),
                    [this, path]
                    {
                        open_local(project_path(path));
                    });
                std::map<str, std::set<str>> pages;
                auto                         collect = [&](const Index &source, const str &page)
                {
                    for (const auto &file : source.files)
                    {
                        if (file.page())
                        {
                            for (const auto &use : resource_uses(*file.session.document()))
                            {
                                pages[use.key].insert(page);
                            }
                        }
                    }
                };
                collect(index, index.files.front().name);
                bool incomplete = false;
                if (catalog->contains("pages") && catalog->at("pages").is_array())
                {
                    for (const auto &page : catalog->at("pages"))
                    {
                        if (!page.is_string() || page == index.files.front().name)
                        {
                            continue;
                        }
                        auto other = read(root, page.get<fs::path>());
                        if (other)
                        {
                            collect(*other, page.get<str>());
                        }
                        else
                        {
                            incomplete = true;
                        }
                    }
                }
                for (const str group : {night ? "dark" : "light", "assets"})
                {
                    for (auto &[key, item] : catalog->at(group).items())
                    {
                        str affected;
                        for (const auto &page : pages[key])
                        {
                            affected += "  " + page;
                        }
                        if (affected.empty())
                        {
                            affected = "可能未使用 · 请复核动态引用";
                        }
                        if (incomplete)
                        {
                            affected += " · 索引不完整";
                        }
                        auto label = "主题    " + key;
                        if (item.is_string() && item.get_ref<const str &>().starts_with("#"))
                        {
                            label += "    颜色";
                        }
                        if (key == "family" || key == "font")
                        {
                            label += "    字体";
                        }
                        if (group == "assets")
                        {
                            const auto ext = item.get<fs::path>().extension();
                            label          = (ext == ".ttf" || ext == ".otf" || ext == ".ttc" ? "字体    "
                                              : ext == ".ico" || ext == ".svg"                ? "图标    "
                                                                                              : "图片    ") +
                                             key;
                        }
                        if (group == "assets" && !StudioProfile::local(root, item.get<fs::path>()))
                        {
                            label = "文件缺失    " + key;
                        }
                        add(label, item.dump() + "    " + affected,
                            [this, path, group, key, affected]
                            {
                                auto edit = theme_value(root, path, group, key);
                                if (!edit)
                                {
                                    note(edit.error().message);
                                    return;
                                }
                                theme_edit       = std::move(*edit);
                                auto       token = Json::parse(theme_edit->text);
                                const bool color = token.is_string() && token.get_ref<const str &>().starts_with("#") &&
                                                   bool(attribute_color->set_value(token.get<str>()));
                                take(attribute_color->set_visibility(color ? Visibility::Visible
                                                                           : Visibility::Collapsed));
                                take(theme_value_row->set_visibility(Visibility::Visible));
                                take(attribute_input->set_visibility(color ? Visibility::Collapsed
                                                                           : Visibility::Visible));
                                auto layout = attribute_input->layout();
                                auto ext    = group == "assets" ? token.get<fs::path>().extension() : fs::path {};
                                bool thumbnail =
                                    std::set<fs::path> {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".ico", ".webp"}
                                        .contains(ext);
                                str image;
                                if (thumbnail)
                                {
                                    auto asset = StudioProfile::local(root, token.get<fs::path>());
                                    if (asset)
                                    {
                                        image = asset->path();
                                    }
                                }
                                thumbnail = !image.empty();
                                take(resource_thumbnail->set_source(std::move(image)));
                                take(resource_thumbnail->set_visibility(thumbnail ? Visibility::Visible
                                                                                  : Visibility::Collapsed));
                                layout.column_span = thumbnail ? 1 : 2;
                                take(attribute_input->set_layout(layout));
                                take(attribute_input->set_read_only(false));
                                take(attribute_input->set_text(theme_edit->text));
                                take(attribute_label->set_text("主题    " + key));
                                take(attribute_status->set_text(affected));
                                take(apply_attribute->set_enabled(true));
                                take(reset_attribute->set_enabled(true));
                                take(trace_attribute->set_enabled(false));
                                window.focus(color ? attribute_color->id() : attribute_input->id());
                                take(attribute_input->select({0, theme_edit->text.size()}));
                                note("编辑 " + group + "." + key + "    JSON 值 · 应用保存，重置取消    " + affected);
                            });
                        if (group == "assets" && !label.starts_with("字体") &&
                            StudioProfile::local(root, item.get<fs::path>()))
                        {
                            auto relative = project_path(item.get<fs::path>());
                            add("打开资源    " + key, relative,
                                [this, relative]
                                {
                                    open_local(relative);
                                });
                        }
                        if (selected.size() == 1)
                        {
                            add("重命名资源    " + key, "打开主题与引用页草稿，逐文件撤销和保存",
                                [this, path, key]
                                {
                                    request_text("新资源键 · 生成草稿", key,
                                                 [this, path, key](UiSourceBuffer &, const str &name) -> Status
                                                 {
                                                     if (name.empty() || name == key)
                                                     {
                                                         return StudioProfile::invalid("请输入不同的非空名称");
                                                     }
                                                     pending.push_back(
                                                         [this, path, key, name]
                                                         {
                                                             rename_resource(path, key, name);
                                                         });
                                                     return {};
                                                 });
                                });
                        }
                    }
                }
            }
            else
            {
                add("未关联共享主题", "在页面预览配置中指定 theme 文件");
            }
        }
        else
        {
            if (!events && config.contains("sample") && config.at("sample").contains("items"))
            {
                add(sample_mode == "empty" ? "恢复模拟列表" : "预览空列表", "不启动业务脚本",
                    [this]
                    {
                        sample_mode = sample_mode == "empty" ? "" : "empty";
                        design_file.reset();
                    });
            }
            if (selected.size() != 1 || (!events && !attribute_index))
            {
                note("请先选择一个控件和目标属性");
                return;
            }

            const auto &node = index.files[*active].session.document()->snapshot()->nodes.at(design_node - 1);
            title += "    ·    " + (node.name.empty() ? node.type : node.name);
            auto       schema   = config.value("bindings", Json::object());
            auto       fields   = schema.value("fields", Json::object());
            auto       commands = schema.value("commands", Json::object());
            const bool input    = node.type == "TextBox";
            const bool button   = node.type == "Button";
            if (events)
            {
                std::map<str, size_t> signatures;
                if (definition)
                {
                    auto source = index.files[*definition].session.document()->snapshot();
                    if (source)
                    {
                        auto component = std::ranges::find(source->components, node.type, &UiSourceComponent::name);
                        if (component != source->components.end())
                        {
                            for (const auto &emission : component->emissions)
                            {
                                auto [it, added] = signatures.emplace(emission.name, emission.arity);
                                if (!added)
                                {
                                    it->second = std::min(it->second, emission.arity);
                                }
                            }
                        }
                    }
                }
                else if (button || input)
                {
                    signatures.emplace(button ? "Click" : "EditCompleted", input ? 1 : 0);
                }
                std::map<str, str> declarations;
                for (const auto &item : node.events)
                {
                    const auto range = item.declaration;
                    auto       source =
                        index.files[*active].session.document()->text().substr(range.begin, range.end - range.begin);
                    declarations[item.name] = source;
                    add("定位    " + item.name, source,
                        [this, range]
                        {
                            auto file = *active;
                            toggle_design();
                            open(file, range, true);
                        });
                }
                for (const auto &[event, arity] : signatures)
                {
                    const auto &existing = declarations[event];
#ifdef STUDIO_PROJECT_TOOL
                    if (!definition && button && !node.name.empty() && !node.dynamic && existing.empty())
                    {
                        add("新建脚本命令    " + node.name, "预览 Click 和脚本方法",
                            [this, name = node.name]
                            {
                                project_center(name);
                            });
                    }
#endif
                    for (auto &[name, args] : commands.items())
                    {

                        const auto script = schema.value("root", str("script")) == "script";
                        if (!definition && button && args == Json::array({"string"}))
                        {
                            const auto method        = str(script ? "script." : "model.") + name;
                            auto       bind_argument = [this, event, method](UiSourceBuffer &doc, str argument)
                            {
                                return doc.set_event(TypeDB::instance().snapshot(), doc.revision(), design_node, event,
                                                     method + "(" + argument + ")", true);
                            };
                            add("固定参数    " + name, event + "    输入文本实参",
                                [this, name, bind_argument]
                                {
                                    request_text("命令参数    " + name, "",
                                                 [bind_argument](UiSourceBuffer &doc, const str &text)
                                                 {
                                                     return bind_argument(doc, Json(text).dump());
                                                 });
                                });
                            for (const auto &[path, spec] : fields.items())
                            {
                                if (spec.at("type") == "string" && spec.value("role", "") != "series")
                                {
                                    add("字段参数    " + name + "    " + path, event + "    读取当前值",
                                        [this, bind_argument, path]
                                        {
                                            auto doc = take(projection->candidate(index.files[*active]));
                                            if (auto result = bind_argument(*doc, path); !result)
                                            {
                                                note(result.error().message);
                                                return;
                                            }
                                            commit_design(doc->text(), design_node);
                                        });
                                }
                            }
                        }
                        if (args.size() > arity ||
                            (!definition && input && !args.empty() && args != Json::array({"string"})))
                        {
                            add(str(existing.empty() ? "绑定命令    " : "替换事件    ") + name,
                                event + " " + args.dump() + " · 事件参数不匹配");
                            continue;
                        }
                        auto action = str(script ? "script." : "model.") + name + "(";
                        for (size_t i = 0; i < args.size(); ++i)
                        {
                            action += (i ? ", arg" : "arg") + std::to_string(i);
                        }
                        action += ")";
                        if (script && existing == "on " + str(event) + " { " + action + " }")
                        {
                            add("转到方法    " + name, "打开脚本定义",
                                [this, name]
                                {
                                    auto app_path = StudioProfile::local(root, "app.json");
                                    if (!app_path)
                                    {
                                        note("找不到项目 app.json");
                                        return;
                                    }
                                    auto file = read_ui_source_file(*app_path);
                                    if (!file)
                                    {
                                        note(file.error().message);
                                        return;
                                    }
                                    auto app = Json::parse(file->text, nullptr, false);
                                    if (!app.contains("script") || !app["script"].contains("entry") ||
                                        !app["script"]["entry"].is_string())
                                    {
                                        note("项目缺少脚本入口");
                                        return;
                                    }
                                    auto path = StudioProfile::local(root, app["script"]["entry"].get<fs::path>());
                                    if (!path)
                                    {
                                        note(path.error().message);
                                        return;
                                    }
                                    open_local(project_path(fs::u8path(path->path()).lexically_relative(root)), name);
                                });
                            continue;
                        }
                        add(str(existing.empty() ? "绑定命令    " : "替换事件    ") + name,
                            str(event) + "    " + action,
                            [this, action, event, input = input && !definition]
                            {
                                auto   doc   = take(projection->candidate(index.files[*active]));
                                auto   types = TypeDB::instance().snapshot();
                                Status status;
                                if (input)
                                {
                                    status = doc->set_expression(types, doc->revision(), design_node, "CompleteOnEnter",
                                                                 "true", true);
                                }
                                if (status)
                                {
                                    status = doc->set_event(types, doc->revision(), design_node, event, action, true);
                                }
                                if (!status)
                                {
                                    note(status.error().message);
                                    return;
                                }
                                commit_design(doc->text(), design_node);
                                note("已配置事件    " + action);
                            });
                    }
                }
            }
            else
            {
                const auto &field = attributes[*attribute_index];
                title += "." + field.name;
                const auto id        = field.type ? field.type->id() : null_type_id();
                auto       writeback = [&](const str &path, const Json &spec) -> str
                {
                    if (!spec.value("writable", false))
                    {
                        return {};
                    }
                    auto       setter = spec.value("setter", str {});
                    const bool script = path.starts_with("script.");
                    if (!setter.empty() && commands.contains(setter) && commands.at(setter) == Json::array({"string"}))
                    {
                        return str(script ? "script." : "model.") + setter + "(arg0)";
                    }

                    return {};
                };
                // Only replace an existing writeback if it matches the selected field and the generated action exactly.
                std::vector<UiSourceReplacement> remove;
                bool                             custom = false;
                if (input && field.name == "Text")
                {
                    auto literal = field.literal;
                    for (const auto &handler : node.events)
                    {
                        if (handler.name != "Changed" && handler.name != "EditCompleted")
                        {
                            continue;
                        }
                        const auto range = handler.declaration;
                        auto source = index.files[*active].session.document()->text().substr(range.begin,
                                                                                             range.end - range.begin);
                        bool generated = false;
                        for (const auto &[path, spec] : fields.items())
                        {
                            const auto &expression = path;
                            auto        action     = writeback(path, spec);
                            if (literal == expression && !action.empty() &&
                                source == "on " + handler.name + " { " + action + " }")
                            {
                                remove.push_back({range, source, {}});
                                generated = true;
                                break;
                            }
                        }
                        custom |= !generated;
                    }
                }
                StudioProfile::apply_sample(config, sample_mode);
                auto mock = StudioProfile::resources(root, config,
                                                     preview_language.value_or(config.value("language", str("en"))),
                                                     preview_dark.value_or(config.value("dark", dark)));
                if (!mock)
                {
                    note(mock.error().message);
                    return;
                }
                for (auto &[path, spec] : fields.items())
                {
                    auto type   = spec.at("type").get<str>();
                    bool script = path.starts_with("script.");
                    if (auto reason = StudioProfile::binding_issue(path, spec, *mock); !reason.empty())
                    {
                        add(path, reason);
                        continue;
                    }
                    const bool series = spec.value("role", "") == "series";
                    bool       compatible =
                        series ? node.type == "CartesianChart" && field.name == "Series"
                               : (type == "string" && id == get_type_id<str>()) ||
                                     (type == "bool" && id == get_type_id<bool>()) ||
                                     (type == "number" && (field.name == "Text" || id == get_type_id<float>() ||
                                                           id == get_type_id<double>()));
                    const auto &expression = path;
                    str         detail     = type + (spec.value("writable", false) ? " · 可写    " : " · 只读    ") +
                                             spec.value("constraint", str {});
                    if (mock->contains(path))
                    {
                        detail += "    预览值 " + mock->at(path).dump();
                    }
                    auto apply = [this, expression, name = field.name, remove](str event, str action)
                    {
                        auto   doc   = take(projection->candidate(index.files[*active]));
                        auto   types = TypeDB::instance().snapshot();
                        Status status;
                        if (!remove.empty())
                        {
                            status = doc->apply(doc->revision(), remove);
                        }
                        if (status)
                        {
                            status =
                                doc->set_expression(types, doc->revision(), design_node, name,
                                                    event == "bind" ? "bind(" + expression + ")" : expression, true);
                        }
                        if (status && event == "EditCompleted")
                        {
                            status = doc->set_expression(types, doc->revision(), design_node, "CompleteOnEnter", "true",
                                                         true);
                        }
                        if (status && !event.empty() && event != "bind")
                        {
                            status = doc->set_event(types, doc->revision(), design_node, event, action, true);
                        }
                        if (!status)
                        {
                            note(status.error().message);
                            return;
                        }
                        commit_design(doc->text(), design_node);
                        note("已配置绑定    " + name + "    " + expression + "    " + event);
                    };
                    if (compatible && !custom)
                    {
                        add("单向    " + path, detail,
                            [apply]
                            {
                                apply({}, {});
                            });
                    }
                    if (!series && field.name == "Text" && !input &&
                        (type == "string" || type == "number" || type == "bool"))
                    {
                        auto prompt = [this, path](str caption, str initial, auto expression)
                        {
                            request_text(caption + "    " + path, initial,
                                         [this, path, expression](UiSourceBuffer &doc, const str &value) -> Status
                                         {
                                             auto code = expression(path, value);
                                             if (!code)
                                             {
                                                 return std::unexpected(code.error());
                                             }
                                             return doc.set_expression(TypeDB::instance().snapshot(), doc.revision(),
                                                                       design_node, "Text", *code, true);
                                         });
                        };
                        if (type == "bool")
                        {
                            add("条件文本    " + path, detail + "    真值与假值",
                                [prompt]
                                {
                                    prompt("真值与假值，用 | 分隔", "是|否",
                                           [](const str &path, const str &value) -> Result<str>
                                           {
                                               auto pos = value.find('|');
                                               if (pos == str::npos)
                                               {
                                                   return StudioProfile::invalid("请输入真值|假值");
                                               }
                                               return path + " ? " + Json(value.substr(0, pos)).dump() + " : " +
                                                      Json(value.substr(pos + 1)).dump();
                                           });
                                });
                        }
                        else
                        {
                            add("格式文本    " + path, detail + "    使用 {0} 插入字段",
                                [prompt]
                                {
                                    prompt("格式文本", "数值 {0}",
                                           [](const str &path, const str &value) -> Result<str>
                                           {
                                               if (!value.contains("{0}"))
                                               {
                                                   return StudioProfile::invalid("请保留 {0} 占位符");
                                               }
                                               return "tr(" + Json(value).dump() + ", " + path + ")";
                                           });
                                });
                            if (type == "string")
                            {
                                add("空值替代    " + path, detail + "    空字符串时显示备用文本",
                                    [prompt]
                                    {
                                        prompt("空字符串替代", "未填写",
                                               [](const str &path, const str &value) -> Result<str>
                                               {
                                                   return path + " == \"\" ? " + Json(value).dump() + " : " + path;
                                               });
                                    });
                            }
                        }
                    }
                    if (!compatible)
                    {
                        add(path, detail + " · 目标类型不匹配");
                        continue;
                    }
                    if (custom)
                    {
                        add(path, "已有自定义输入事件，请在源码核对写回逻辑");
                        continue;
                    }
                    if (!input || field.name != "Text" || !spec.value("writable", false))
                    {
                        continue;
                    }
                    if (script && spec.value("setter", str {}).empty())
                    {
                        add("双向    " + path, "输入时写回模型",
                            [apply]
                            {
                                apply("bind", {});
                            });
                        continue;
                    }
                    auto action = writeback(path, spec);
                    if (action.empty())
                    {
                        add("双向    " + path, "缺少单文本参数的写回命令");
                        continue;
                    }
                    for (str event : {"EditCompleted", "Changed"})
                    {
                        add("双向    " + path + (event == "Changed" ? "    输入时" : "    回车确认"),
                            detail + "    " + event,
                            [apply, event, action]
                            {
                                apply(event, action);
                            });
                    }
                }
            }
        }
        if (options.empty())
        {
            note(kind == Options::Components ? "没有可定位的组件实例" : "没有可用描述");
            return;
        }
        const auto file      = *active;
        const auto document  = index.files[file].session.document();
        const auto selection = selected;
        const auto node      = design_node;
        const auto revision  = design_revision;
        // Numeric keys are local to this action list. A previous palette may use the same key.
        take(palette->set_source({}, {}));
        take(palette->set_source(
            [options = std::move(options)]
            {
                return options;
            },
            [this, file, document, selection, node, revision, actions = std::move(actions)](const str &id) -> Status
            {
                auto action = actions.at(std::stoul(id));
                pending.push_back(
                    [this, file, document, selection, node, revision, action]
                    {
                        if (current_design() && active == file && index.files[file].session.document() == document &&
                            selected == selection && design_node == node && design_revision == revision && action)
                        {
                            action();
                        }
                        else
                        {
                            note("原文档、选区或版本已变化，未应用工具结果，请重新打开工具");
                        }
                    });
                return {};
            }));
        take(palette_title->set_text(title));
        take(palette->set_query(query));
        take(suggestions->open_from(*popup_anchor));
        window.focus(palette->query_box().id());
        note(title);
    }
} // namespace StudioProject
