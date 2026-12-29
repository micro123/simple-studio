#pragma once
#include "project_path.hpp"
#include <libsimple/native_gui/source_file.hpp>
#include <libsimple/native_gui/ui_source.hpp>
#include <filesystem>
#include <map>
#include <set>

namespace StudioProject
{
    using namespace Simple;
    using namespace Simple::NativeGui;

    struct Position
    {
        size_t        file {};
        UiSourceRange range;
        bool          operator==(const Position &) const = default;
    };

    struct Symbol
    {
        str                     title;
        UiSourceRange           range;
        std::optional<Position> target;
        str                     problem;
    };

    struct File
    {
        str                        name;
        NativeDesigner::SourceFile session;
        std::map<str, Symbol>      imports;
        std::vector<Symbol>        symbols;
        bool                       image {}, reopen {};

        bool page() const
        {
            return name.ends_with(".gui");
        }
    };

    struct Index
    {
        std::vector<File>     files;
        std::map<str, bool>   controls;
        std::set<str>         project_controls;
        size_t                components {};
        bool                  imports_changed {};
        void                  rebuild();
        std::vector<Position> problems;
    };

    struct Completion
    {
        u64                revision;
        UiSourceRange      range;
        str                prefix;
        std::map<str, str> candidates;
    };

    Completion    complete(const Index &, size_t file, TextSelection selection);
    Result<Index> read(const std::filesystem::path &root, const std::filesystem::path &entry);
} // namespace StudioProject
