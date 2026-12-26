#pragma once
#include "project.hpp"
#include <libsimple/native_gui/ui_document.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>

namespace StudioProject
{
    // A private projection of indexed buffers for the public file-based import resolver.
    class DesignSnapshot
    {
        std::filesystem::path directory;

    public:
        DesignSnapshot()                       = default;
        DesignSnapshot(const DesignSnapshot &) = delete;
        ~DesignSnapshot();
        Status                                  stage(const Index &index);
        Path                                    path(const File &file) const;
        Result<std::unique_ptr<UiSourceBuffer>> candidate(const File &file) const;
        Result<UiDocument>                      freeze(const File &file) const;
    };

    struct Placement
    {
        size_t                           parent {}, slot {SIZE_MAX};
        std::vector<std::pair<str, str>> attributes;
        bool                             duplicate {};
    };

    Result<size_t> place_node(UiSourceBuffer &doc, size_t moving, const Placement &, const str &type);
    Status         replace_source(UiSourceBuffer &doc, u64 revision, const str &text);

    struct Extraction
    {
        size_t owner {};
        u64    revision {};
        str    name, relative, original, changed, definition, diff;
    };

    Result<Extraction> extract(const Index &, size_t owner, size_t node, str name, const DesignSnapshot &);
} // namespace StudioProject
