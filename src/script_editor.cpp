#include "widgets.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/source_file.hpp>
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/core/os/process.hpp>
#include <libsimple/core/execution/task_scope.hpp>
#include <nlohmann/json.hpp>
#include <cstdlib>
#include <iostream>
#include <regex>
#include <map>
#include <set>
using namespace StudioUi;

namespace
{
    using Json = nlohmann::json;

    Result<Json> query_service(SubProcessOptions options, const str &source, StopToken stop)
    {
        auto fail = [](str message)
        {
            return std::unexpected(Error {ErrorKind::InvalidState, "studio.language", 0, std::move(message)});
        };
        options.stdin_mode = options.stdout_mode = SubProcessStreamMode::Pipe;
        options.stderr_mode                      = SubProcessStreamMode::Null;
        SubProcess child;
        if (auto result = child.start(std::move(options)); !result)
        {
            return fail(result.error().message);
        }
        auto                deadline = SteadyClock::now() + std::chrono::seconds(10);
        std::span<const u8> input(reinterpret_cast<const u8 *>(source.data()), source.size());
        while (!input.empty())
        {
            auto sent = child.write_stdin(input, deadline);
            if (!sent)
            {
                return fail(sent.error().message);
            }
            input = input.subspan(*sent);
        }
        child.close_stdin();
        str                  output;
        std::array<u8, 8192> buffer;
        while (!stop.stop_requested() && SteadyClock::now() < deadline)
        {
            auto count = child.read_stdout(buffer, SteadyClock::now() + std::chrono::milliseconds(100));
            if (!count)
            {
                if (count.error().kind == ErrorKind::TimedOut)
                {
                    continue;
                }
                return fail(count.error().message);
            }
            if (!*count)
            {
                auto result = Json::parse(output, nullptr, false);
                if (!result.is_object())
                {
                    return fail("Language service unavailable");
                }
                if (result.contains("error"))
                {
                    return fail(result["error"].get<str>());
                }
                return result;
            }
            output.append(reinterpret_cast<const char *>(buffer.data()), *count);
        }
        return fail("Language service timed out");
    }

    struct Language
    {
        bool                              lua, cpp;
        std::map<str, size_t>             members;
        std::vector<TextPresentationSpan> spans;

        void scan(const str &source)
        {
            spans.clear();
            members.clear();
            static const std::regex python(
                R"rx(#[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|[a-zA-Z_]\w*|\d+(?:\.\d+)?)rx");
            static const std::regex script(
                R"rx(--[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|[a-zA-Z_]\w*|\d+(?:\.\d+)?)rx");
            static const std::regex native(
                R"rx(//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|[a-zA-Z_]\w*|\d+(?:\.\d+)?)rx");
            static const std::set<str> keywords {
                "namespace", "struct",   "public",  "private", "auto",     "int",      "const", "void",  "static",
                "constexpr", "override", "virtual", "using",   "typename", "template", "enum",  "bool",  "double",
                "def",       "function", "end",     "return",  "class",    "if",       "then",  "else",  "elif",
                "for",       "while",    "in",      "local",   "try",      "except",   "with",  "as",    "import",
                "from",      "self",     "nil",     "None",    "True",     "False",    "true",  "false", "and",
                "not",       "or",       "assert",  "do",      "break",    "pass"};
            str previous;
            for (std::sregex_iterator i(source.begin(), source.end(),
                                        cpp   ? native
                                        : lua ? script
                                              : python),
                 end;
                 i != end;
                 ++i)
            {
                str    word = i->str();
                size_t pos  = i->position();
                Color  color;
                if (word[0] == '#' || word.starts_with("--") || word.starts_with("//") || word.starts_with("/*"))
                {
                    color = {.51f, .68f, .57f, 1};
                }
                else if (word[0] == '"' || word[0] == '\'')
                {
                    color = {.98f, .76f, .52f, 1};
                    if (previous == "name" && word.size() > 2)
                    {
                        members.try_emplace(word.substr(1, word.size() - 2), pos + 1);
                    }
                    if (word == "\"name\"" || word == "'name'")
                    {
                        word = "name";
                    }
                }
                else if (keywords.contains(word))
                {
                    color = {.82f, .68f, 1, 1};
                }
                else if (std::isdigit(word[0]))
                {
                    color = {.5f, .86f, .76f, 1};
                }
                else if ((cpp && (previous == "struct" || previous == "namespace" || previous == "enum" ||
                                  (pos + word.size() < source.size() && source[pos + word.size()] == '(' &&
                                   !previous.empty() && previous != "return" && pos &&
                                   std::isspace(static_cast<unsigned char>(source[pos - 1]))))) ||
                         (lua && previous == "function") || previous == "def" || previous == "class" ||
                         (lua && ((pos >= 14 && source.substr(pos - 14, 14) == "function self:") ||
                                  (pos >= 9 && source.substr(pos - 9, 9) == ".actions:"))))
                {
                    members[word] = pos;
                    color         = {.5f, .78f, 1, 1};
                }
                else
                {
                    if (previous == "self" && pos && source[pos - 1] == '.')
                    {
                        members.try_emplace(word, pos);
                    }
                    previous = word;
                    continue;
                }
                previous = word;
                if (spans.size() < 65536)
                {
                    spans.push_back({pos, pos + size_t(i->length()), color});
                }
            }
        }
    };
} // namespace
int main(int argc, char **argv)
try
{
    if (argc < 2 || argc > 4 || (argc == 4 && str(argv[2]) != "--member"))
    {
        return 2;
    }
    auto               file = take(NativeDesigner::SourceFile::open(Path {argv[1]}));
    auto               doc  = file.document();
    ApplicationOptions options;
    options.window.title  = "Studio Script - " + file.path()->filename();
    options.window.width  = 900;
    options.window.height = 640;
    options.rendering     = take(software_backend());
    auto font             = take(resolve_system_font("monospace", U"0Aa"));
    options.default_font  = Platform::Text::FontRegistration {.path       = font.path.to_string(),
                                                              .family     = "Studio Code",
                                                              .face_index = font.face_index};
    auto  app             = take(Application::create(std::move(options)));
    auto &window          = app->window();
    take(window.set_theme({
        .foreground = Color {.86f, .9f, .98f, 1},
        .font_size  = 16
    }));
    auto root = std::make_unique<Container>(Flow::Grid);
    take(root->set_grid_columns({GridTrack::star()}));
    take(root->set_grid_rows({GridTrack::automatic(), GridTrack::star(), GridTrack::automatic()}));
    take(root->set_layout({.padding = 14, .gap = 10}));
    take(root->set_style({
        .background = Color {.1f, .12f, .16f, 1}
    }));
    auto info   = label(*root, "Ctrl+J  Complete     F12  Definition     Ctrl+S  Save     Ctrl+Shift+Q  Discard",
                        {.62f, .76f, .99f, 1}, 14);
    auto editor = add<TextArea>(*root, {.padding = 12, .flex = 1});
    take(editor->set_style({
        .foreground = Color {.87f,  .9f,  .96f, 1},
        .background = Color {.065f, .08f, .11f, 1}
    }));
    take(editor->set_document_source(doc));
    take(editor->set_line_numbers(true));
    take(editor->set_accepts_tab(true));
    editor->set_wrap(false);
    auto status = label(*root, "Ready", {.67f, .73f, .83f, 1}, 14);
    window.set_root(std::move(root));
    Language language {str(argv[1]).ends_with(".lua"),
                       !str(argv[1]).ends_with(".lua") && !str(argv[1]).ends_with(".py")};
    bool     discard  = false;
    u64      revision = 0;
    auto     update   = take(app->updating.connect(
        [&]
        {
            if (revision == doc->revision())
            {
                return;
            }
            discard  = false;
            revision = doc->revision();
            language.scan(doc->view());
            (void)editor->set_text_presentation(editor->text_revision(), language.spans);
            (void)status->set_text(
                std::format("{}   •   {} members", doc->dirty() ? "Unsaved" : "Saved", language.members.size()));
        }));
    auto     python = std::getenv("STUDIO_PYTHON"), tools = std::getenv("STUDIO_TOOLS");
    auto     server = std::getenv(language.cpp ? "STUDIO_CLANGD" : language.lua ? "STUDIO_LUA_LS" : "STUDIO_PYRIGHT");
    std::shared_ptr<TaskScope>      scope;
    std::optional<TaskHandle<Json>> task;
    TaskCompletionConnection        completion;
    auto                            word = [&](bool jump)
    {
        const auto &text  = doc->view();
        auto        at    = editor->buffer().selection().caret;
        auto        first = at, last = at;
        auto        valid = [](unsigned char c)
        {
            return std::isalnum(c) || c == '_';
        };
        while (first && valid(text[first - 1]))
        {
            --first;
        }
        while (last < text.size() && valid(text[last]))
        {
            ++last;
        }
        auto prefix = text.substr(first, (jump ? last : at) - first);
        if (server && *server && python && tools && std::getenv("STUDIO_ROOT"))
        {
            if (task)
            {
                return;
            }
            if (!scope)
            {
                scope = take(TaskScope::create(app->runtime().task_environment(), {.max_outstanding_tasks = 1}));
            }
            SubProcessOptions options;
            options.executable = Path {python};
            options.arguments  = {"-I",
                                  "-B",
                                  "-X",
                                  "utf8",
                                  (Path {tools} / "source_service.py").path(),
                                  file.path()->path(),
                                  std::to_string(at),
                                  jump ? "definition" : "completion"};
            auto job           = scope->submit(
                [options = std::move(options), source = str(text)](TaskContext &ctx) mutable
                {
                    return query_service(std::move(options), source, ctx.stop.stop_token());
                });
            if (!job)
            {
                (void)status->set_text(job.error().message);
                return;
            }
            task = std::move(*job);
            (void)status->set_text("Querying language server...");
            completion = take(task->connect_completion(
                app->runtime().main_executor()->post_target(),
                {.run =
                     [&, first, last, at, jump, prefix, version = doc->revision()]
                 {
                     auto result = task->take_result();
                     completion.disconnect();
                     task.reset();
                     if (version != doc->revision() || at != editor->buffer().selection().caret)
                     {
                         (void)status->set_text("Source or cursor changed");
                         return;
                     }
                     if (!result)
                     {
                         (void)status->set_text(result.error().message);
                         return;
                     }
                     auto &reply = *result;
                     if (jump)
                     {
                         auto offset = reply.at("offset").get<size_t>();
                         auto target = reply.at("path").get<str>();
                         if (reply.at("same").get<bool>())
                         {
                             (void)editor->select({offset, offset + prefix.size()});
                         }
                         else
                         {
                             SubProcess        other;
                             SubProcessOptions launch;
                             launch.executable = Path {argv[0]};
                             launch.arguments  = {target, std::to_string(offset)};
                             if (auto started = other.start(std::move(launch)); !started)
                             {
                                 (void)status->set_text(started.error().message);
                                 return;
                             }
                             (void)other.detach_checked();
                         }
                         (void)status->set_text("Definition    " + Path {target}.filename() + ":" +
                                                reply.at("line").dump());
                         return;
                     }
                     str list, choice;
                     for (auto &item : reply.at("names"))
                     {
                         auto name = item.get<str>();
                         if (!name.starts_with(prefix))
                         {
                             continue;
                         }
                         if (choice.empty())
                         {
                             choice = name;
                         }
                         list += name + "   ";
                         if (list.size() > 80)
                         {
                             break;
                         }
                     }
                     if (choice.empty())
                     {
                         (void)status->set_text("No matching member");
                         return;
                     }
                     (void)editor->select({first, last});
                     (void)editor->replace_selection(choice);
                     (void)info->set_text(list);
                     (void)status->set_text("Completed    " + choice);
                 },
                 .reject = [](Error) {}}));
            return;
        }
        auto match = language.members.lower_bound(prefix);
        if (match == language.members.end() || !match->first.starts_with(prefix) || (jump && match->first != prefix))
        {
            (void)status->set_text("No matching member");
            return;
        }
        if (jump)
        {
            (void)editor->select({match->second, match->second + match->first.size()});
            (void)status->set_text("Definition    " + match->first);
        }
        else
        {
            str list;
            for (auto i = match; i != language.members.end() && i->first.starts_with(prefix) && list.size() < 80; ++i)
            {
                list += i->first + "   ";
            }
            (void)editor->select({first, last});
            (void)editor->replace_selection(match->first);
            (void)info->set_text(list);
        }
    };
    ConnectionGroup keys;
    auto            bind = [&](str gesture, auto callback)
    {
        take(keys.add(window.register_shortcut(take(KeyGesture::parse(gesture)), callback)));
    };
    bind("Ctrl+J",
         [&]
         {
             word(false);
         });
    bind("F12",
         [&]
         {
             word(true);
         });
    bind("Ctrl+S",
         [&]
         {
             auto result = file.save_current();
             (void)status->set_text(result.published()
                                        ? (language.cpp ? "Saved    Rebuild and restart for native changes"
                                                        : "Saved    Check live status in Projects")
                                        : "Save blocked    Check the file version");
         });
    bind("Ctrl+Shift+Q",
         [&]
         {
             if (!doc->dirty() || discard)
             {
                 discard = true;
                 app->request_close();
             }
             else
             {
                 discard = true;
                 (void)status->set_text("Press Ctrl+Shift+Q again to discard changes");
             }
         });
    app->set_close_handler(
        [&]
        {
            if (!doc->dirty() || discard)
            {
                return true;
            }
            (void)status->set_text("Unsaved changes    Ctrl+S to save or Ctrl+Shift+Q twice to discard");
            return false;
        });
    window.focus(editor->id());
    if (argc == 4)
    {
        language.scan(doc->view());
        auto it = language.members.find(argv[3]);
        if (it != language.members.end())
        {
            take(editor->select({it->second, it->second + it->first.size()}));
            take(info->set_text("Definition    " + it->first));
        }
        else
        {
            take(info->set_text("No matching member"));
        }
    }
    if (argc == 3)
    {
        size_t pos = std::min<size_t>(std::stoull(argv[2]), doc->view().size());
        take(editor->select({pos, pos}));
    }
    take(app->run());
    completion.disconnect();
    if (scope)
    {
        scope->request_stop();
    }
    take(app->shutdown());
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
