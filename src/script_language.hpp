#pragma once
#include "widgets.hpp"
#include <map>
#include <set>
#include <regex>

namespace StudioUi
{
    struct Language
    {
        bool                              lua, cpp;
        std::map<str, size_t>             members;
        std::vector<TextPresentationSpan> spans;

        void scan(const str &source, bool dark = true)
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
                    if (!dark)
                    {
                        color[0] *= .48f;
                        color[1] *= .45f;
                        color[2] *= .59f;
                    }
                    spans.push_back({pos, pos + size_t(i->length()), color});
                }
            }
        }
    };
} // namespace StudioUi
