#pragma once
#include "project.hpp"
#include <libsimple/core/message/message.hpp>

namespace StudioProject
{
    enum class Kind
    {
        Control,
        Property,
        Model,
        Resource,
        Translation
    };

    struct Field
    {
        Kind                         kind;
        Position                     site;
        size_t                       node;
        str                          key, title;
        std::optional<MessageSource> message;
        UiSourceRange                declaration;
    };

    struct Fields
    {
        std::vector<Field> rows;
        bool               incomplete {};
    };

    Fields inspect(const Index &index);

    struct ResourceUse
    {
        str           key;
        UiSourceRange call, literal;
    };

    std::vector<ResourceUse> resource_uses(const UiSourceBuffer &doc);

    struct Value
    {
        str                                       location, text;
        bool                                      writable {};
        std::optional<NativeDesigner::SourceFile> profile;
        UiSourceRange                             range;
        str                                       caption;
    };

    Result<Value> lookup(const Index &index, const Field &field, const std::filesystem::path &root,
                         std::optional<bool> night = {}, const std::optional<str> &language = {},
                         bool default_dark = false);
    Result<Value> theme_value(const std::filesystem::path &root, const std::filesystem::path &relative,
                              const str &group, const str &key);
    Status        save_value(Value &value, const std::filesystem::path &root, str text);
    Status        edit_property(UiSourceBuffer &doc, u64 revision, const Field &field, str expression);
} // namespace StudioProject
