#include "workbench.hpp"
#include "script_language.hpp"
#include "source_service.hpp"
#include <cstdlib>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;

    bool Workbench::language_service(str method)
    {
        const auto  id   = *active;
        const auto &file = index.files[id];
        const auto &name = file.name;
        const bool  py = name.ends_with(".py"), lua = name.ends_with(".lua");
        if (!py && !lua && !name.ends_with(".cpp") && !name.ends_with(".cc") && !name.ends_with(".c") &&
            !name.ends_with(".h") && !name.ends_with(".hpp"))
        {
            return false;
        }
        auto variable = py ? "STUDIO_PYRIGHT" : lua ? "STUDIO_LUA_LS" : "STUDIO_CLANGD";
        if (method != "format" && !std::getenv(variable))
        {
            if (method != "diagnostics")
            {
                return false;
            }
            note(str("请配置语言服务    ") + variable);
            return true;
        }
        auto doc       = file.session.document();
        auto selection = tabs.at(id).editor->buffer().selection();
        auto options   = project_command({});
        if (options.arguments.empty())
        {
            return false;
        }
        options.arguments.back() = (Path {options.arguments.back()}.parent() / "source_service.py").path();
        options.arguments.insert(options.arguments.end(),
                                 {file.session.path()->path(), std::to_string(selection.caret), method});
        options.environment.emplace_back("STUDIO_ROOT", Path {root.native()}.path());
        start_tool(
            "语言服务    " + method,
            [options = std::move(options), text = doc->view()](StopToken stop) mutable -> Result<str>
            {
                auto result = query_service(std::move(options), text, stop);
                if (!result)
                {
                    return std::unexpected(result.error());
                }
                return result->dump();
            },
            [this, id, doc, selection, rev = doc->revision(), method](Result<str> response)
            {
                if (active != id || index.files[id].session.document() != doc || doc->revision() != rev ||
                    tabs.at(id).editor->buffer().selection() != selection || window.has_text_composition())
                {
                    note("已忽略旧版本或旧光标的语言服务结果");
                    return;
                }
                if (!response)
                {
                    note("语言服务    " + response.error().message);
                    return;
                }
                auto        result = Json::parse(*response);
                auto       *editor = tabs.at(id).editor;
                const auto &text   = doc->view();
                if (method == "definition")
                {
                    auto path = Path {result.at("path").get<str>()}.get_relative_path(Path {root.native()});
                    history.push_back({
                        {id, {}},
                        rev,
                        selection,
                        editor->text_scroll()
                    });
                    if (result.at("same").get<bool>())
                    {
                        auto at = take(doc->raw_offset(result.at("offset").get<size_t>()));
                        open(id, UiSourceRange {at, at}, true);
                    }
                    else
                    {
                        open_line(path, result.at("line").get<size_t>(), "语言服务定义    " + path);
                    }
                }
                else if (method == "format")
                {
                    auto formatted = result.at("text").get<str>();
                    if (text == formatted)
                    {
                        note("格式无变化");
                        return;
                    }
                    auto changed = doc->replace_view(rev, {0, text.size()}, text, formatted);
                    if (!changed)
                    {
                        note(changed.error().message);
                        return;
                    }
                    take(editor->synchronize_document());
                    edited = true;
                    window.invalidate_close_approval();
                    pending.push_back(
                        [this]
                        {
                            note("已格式化草稿");
                        });
                }
                else if (method == "diagnostics")
                {
                    str report;
                    std::erase_if(issues,
                                  [&](const Issue &issue)
                                  {
                                      return issue.category == "语言" && issue.name == index.files[id].name;
                                  });
                    for (auto &item : result.at("issues"))
                    {
                        issues.push_back({"语言", index.files[id].name, item["message"].get<str>(),
                                          item["line"].get<size_t>(), doc, rev});
                        report += std::format("{}:{}    {}\n", index.files[id].name, item["line"].get<size_t>(),
                                              item["message"].get<str>());
                    }
                    show_console();
                    take(console.output->set_text(report.empty() ? "未发现静态诊断" : report));
                    note(std::format("静态诊断    {} 项    版本 {}", result["issues"].size(), rev));
                }
                else
                {
                    auto end = selection.caret, begin = end;
                    while (begin &&
                           (std::isalnum(static_cast<unsigned char>(text[begin - 1])) || text[begin - 1] == '_'))
                    {
                        --begin;
                    }
                    Completion options {
                        rev,
                        {begin, end},
                        text.substr(begin, end - begin)
                    };
                    for (auto &item : result.at("names"))
                    {
                        auto name = item.get<str>();
                        if (name.starts_with(options.prefix))
                        {
                            options.candidates.emplace(name, "语言服务");
                        }
                    }
                    show_completion(id, std::move(options));
                }
            });
        return true;
    }

    void Workbench::edit_source(str action)
    {
        if (!active || window.has_text_composition())
        {
            return;
        }
        auto &file   = index.files[*active];
        auto *editor = tabs.at(*active).editor;
        if (file.image || !file.session.path())
        {
            return;
        }
        auto       &doc       = *file.session.document();
        auto        selection = editor->buffer().selection();
        const auto &text      = doc.view();
        auto [low, high]      = std::minmax(selection.anchor, selection.caret);
        auto start            = low ? text.rfind('\n', low - 1) + 1 : 0;
        auto end              = std::min(text.size(), text.find('\n', high > low ? high - 1 : high));
        if (action == "indent" || action == "outdent")
        {
            str replacement;
            for (auto line = start;;)
            {
                auto next = std::min(text.find('\n', line), end);
                auto part = std::string_view(text).substr(line, next - line);
                if (action == "indent")
                {
                    replacement += "    ";
                }
                else if (part.starts_with('\t'))
                {
                    part.remove_prefix(1);
                }
                else
                {
                    part.remove_prefix(std::min<size_t>(4, part.find_first_not_of(' ')));
                }
                replacement += part;
                if (next == end)
                {
                    break;
                }
                replacement += '\n';
                line = next + 1;
            }
            if (std::string_view(replacement) == std::string_view(text).substr(start, end - start))
            {
                return;
            }
            take(editor->select({start, end}));
            auto result = editor->replace_selection(replacement);
            if (!result)
            {
                note(result.error().message);
                return;
            }
            take(editor->select({start + replacement.size(), start}));
            window.focus(editor->id());
            note(action == "indent" ? "已增加缩进" : "已减少缩进");
        }
        else if (action == "fold")
        {
            if (editor->line_fold())
            {
                take(editor->set_line_fold({}));
                note("已展开代码");
                return;
            }
            auto first = text.find('\n', start);
            if (first == str::npos)
            {
                note("请选择要折叠的多行");
                return;
            }
            if (end == first)
            {
                auto indent = text.find_first_not_of(" \t", start) - start;
                for (auto line = first + 1; line < text.size(); line = end + 1)
                {
                    auto content = text.find_first_not_of(" \t", line);
                    if (content == str::npos || (text[content] != '\n' && content - line <= indent))
                    {
                        break;
                    }
                    end = std::min(text.size(), text.find('\n', line));
                }
            }
            if (end <= first)
            {
                note("请选择要折叠的多行");
                return;
            }
            take(editor->select({first, first}));
            take(editor->set_line_fold(TextSelection {first, end}));
            note(
                std::format("已折叠 {} 行    Ctrl+M 展开", std::count(text.begin() + first, text.begin() + end, '\n')));
        }
        else if (action == "match")
        {
            str symbols(text.size(), ' ');
            if (file.page())
            {
                for (auto &token : doc.tokens())
                {
                    if (token.kind == UiSourceTokenKind::Symbol)
                    {
                        auto at     = take(doc.view_offset(token.range.begin));
                        symbols[at] = text[at];
                    }
                }
            }
            else
            {
                symbols = text;
                Language lang {file.name.ends_with(".lua"),
                               !file.name.ends_with(".lua") && !file.name.ends_with(".py")};
                lang.scan(text, dark);
                for (auto span : lang.spans)
                {
                    std::fill(symbols.begin() + span.begin, symbols.begin() + span.end, ' ');
                }
            }
            constexpr std::string_view pairs = "()[]{}";
            size_t                     at    = selection.caret;
            if ((at == symbols.size() || pairs.find(symbols[at]) == str::npos) && at)
            {
                --at;
            }
            auto pos = pairs.find(symbols[at]);
            if (pos != str::npos)
            {
                int depth = 1;
                for (auto i = at + (pos % 2 ? -1 : 1); i < symbols.size(); i += (pos % 2 ? -1 : 1))
                {
                    if (symbols[i] == pairs[pos])
                    {
                        ++depth;
                    }
                    if (symbols[i] == pairs[pos ^ 1] && !--depth)
                    {
                        take(editor->select({i, i}));
                        window.focus(editor->id());
                        note("已定位配对括号");
                        return;
                    }
                }
            }
            note("未找到配对括号");
        }
        else if (!file.page())
        {
            if ((action != "format" && action != "diagnostics") || !language_service(action))
            {
                note("当前文档不支持此操作");
            }
        }
        else if (action == "format")
        {
            project_center("@format");
        }
        else if (action == "diagnostics")
        {
            next_problem();
        }
        else
        {
            auto at = take(doc.raw_offset(selection.caret));
            if (auto snapshot = doc.snapshot())
            {
                auto launch = [&](const str &name, UiSourceRange range)
                {
                    if (range.begin <= at && at <= range.end)
                    {
                        project_center("@" + action + " " + name + (action == "rename" ? " " : ""));
                        return true;
                    }
                    return false;
                };
                for (auto &part : snapshot->components)
                {
                    if (launch(part.name, part.name_range))
                    {
                        return;
                    }
                }
                for (auto &node : snapshot->nodes)
                {
                    if (launch(node.type, node.type_range))
                    {
                        return;
                    }
                }
            }
            note("请将光标放在组件定义或引用名称上");
        }
    }
} // namespace StudioProject
