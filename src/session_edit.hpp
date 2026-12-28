#pragma once
#include "widgets.hpp"
#include <libsimple/native_gui/ui_source.hpp>
#include <algorithm>

namespace StudioSession
{
    using namespace StudioUi;

    inline bool same_structure(const UiSourceBuffer &before, const UiSourceBuffer &after)
    {
        auto structure = [](const UiSourceBuffer &document)
        {
            std::vector<UiSourceRange> properties;
            for (const auto &node : document.snapshot()->nodes)
            {
                for (const auto &property : node.properties)
                {
                    properties.push_back(property.declaration);
                }
            }
            str result;
            for (const auto &token : document.tokens())
            {
                if (token.kind == UiSourceTokenKind::Comment ||
                    std::ranges::any_of(properties,
                                        [&](auto range)
                                        {
                                            return token.range.begin >= range.begin && token.range.end <= range.end;
                                        }))
                {
                    continue;
                }
                result += document.text().substr(token.range.begin, token.range.end - token.range.begin) + "\n";
            }
            return result;
        };
        return before.snapshot() && after.snapshot() && structure(before) == structure(after);
    }
} // namespace StudioSession
