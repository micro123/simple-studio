#pragma once
#include "project.hpp"
#include "artboards.hpp"

namespace StudioProject
{
    struct LibraryEntry
    {
        str                   name, file, scope, detail;
        Position              declaration;
        u64                   revision {};
        std::vector<Position> references;
        std::vector<str>      affected;
        std::vector<str>      required;
        std::vector<str>      slots;
        str                   token_group, token_value;
        bool                  component {};
    };

    std::vector<LibraryEntry> design_library(const Index &index);
    Result<size_t> insert_library_component(UiSourceBuffer &document, const TypeRegistrySnapshot &types, size_t parent,
                                            const str &owner, const LibraryEntry &entry,
                                            std::span<const std::pair<str, str>> inputs);

    struct DesignLibrary
    {
        FormFlyout                                               *dialog {};
        TextBox                                                  *search {};
        ListBox                                                  *entries {}, *uses {};
        TextArea                                                 *parameters {};
        TextBlock                                                *details {}, *state {};
        Simple::NativeGui::ImageViewport                         *thumbnail {};
        Container                                                *columns {};
        Button                                                   *insert {}, *definition {}, *preview {}, *compare {};
        std::vector<LibraryEntry>                                 items;
        std::vector<size_t>                                       rows;
        std::map<str, std::vector<std::pair<str, str>>>           tool_arguments;
        std::map<size_t, u64>                                     versions;
        size_t                                                    selected {};
        std::optional<size_t>                                     owner;
        size_t                                                    parent {};
        u64                                                       owner_revision {}, generation {};
        std::shared_ptr<TaskScope>                                scope;
        std::optional<TaskHandle<std::shared_ptr<ArtboardBatch>>> task;
        std::shared_ptr<ArtboardBatch>                            rendered;
        std::optional<LibraryEntry>                               requested;
        ~DesignLibrary();
    };
} // namespace StudioProject
