#include "session_edit.hpp"
#include <iostream>
using namespace StudioUi;
int main()
try
{
    auto make = [](str body)
    {
        return take(UiSourceBuffer::create("component Main { Panel Root { " + body + " } }"));
    };
    auto before     = make(R"(Button Action { Text: "Before"; Width: 140; })");
    auto properties = make(R"(Button Action { Text: "After"; Width: 180; Height: 40; })");
    auto removed    = make(R"(Button Action { })");
    if (!StudioSession::same_structure(*before, *properties) || !StudioSession::same_structure(*before, *removed))
    {
        return 1;
    }
    for (const auto &body : {str {}, str {R"(Button Other { Text: "Before"; Width: 140; })"},
                             str {R"(TextBlock Action { Text: "Before"; Width: 140; })"},
                             str {R"(Button Action { Text: "Before"; Width: 140; } Button Extra {})"},
                             str {R"(Button Action { Text: "Before"; Width: 140; on Click { actions.go() } })"}})
    {
        if (StudioSession::same_structure(*before, *make(body)))
        {
            return 2;
        }
    }
    std::cout << "runtime property-only policy passed\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what();
    return 3;
}
