#include "project_properties.hpp"
#include "profile.hpp"
#include <libsimple/core/i18n/source.hpp>
#include <libsimple/native_gui/ui_catalog.hpp>

namespace StudioProject
{
    using namespace StudioProfile;

    std::vector<ResourceUse> resource_uses(const UiSourceBuffer &doc)
    {
        std::vector<ResourceUse> uses;
        auto                     tokens = doc.tokens();
        std::erase_if(tokens,
                      [](const auto &token)
                      {
                          return token.kind == UiSourceTokenKind::Comment;
                      });
        auto text = [&](const UiSourceToken &token)
        {
            auto range = token.range;
            return std::string_view(doc.text()).substr(range.begin, range.end - range.begin);
        };
        for (auto it = tokens.begin(); tokens.end() - it >= 4; ++it)
        {
            if (text(*it).compare("resource") != 0 || (it != tokens.begin() && text(it[-1]).compare(".") == 0) ||
                text(it[1]).compare("(") != 0 || it[2].kind != UiSourceTokenKind::String ||
                text(it[3]).compare(")") != 0)
            {
                continue;
            }
            auto literal = Json::parse(text(it[2]), nullptr, false);
            if (literal.is_string())
            {
                uses.push_back({
                    literal.get<str>(),
                    {it->range.begin, it[3].range.end},
                    it[2].range
                });
            }
        }
        return uses;
    }

    Fields inspect(const Index &index)
    {
        Fields result;
        result.incomplete = index.imports_changed;
        for (size_t id = 0; id < index.files.size(); ++id)
        {
            const auto &file = index.files[id];
            if (!file.page())
            {
                continue;
            }
            const auto &doc    = *file.session.document();
            auto        source = doc.snapshot();
            if (!source)
            {
                result.incomplete = true;
                continue;
            }
            for (const auto &[path, symbol] : file.imports)
            {
                result.incomplete |= !symbol.target;
            }
            auto calls = I18n::scan_source_calls(doc.text(), I18n::SourceLanguage::NativeGui);
            if (!calls)
            {
                result.incomplete = true;
            }
            auto resources = resource_uses(doc);
            auto slice = [&](UiSourceRange range)
            {
                return std::string_view(doc.text()).substr(range.begin, range.end - range.begin);
            };
            for (const auto &node : source->nodes)
            {
                if (node.properties.empty())
                {
                    continue;
                }
                auto      &rows = result.rows;
                const auto name = node.name.empty() ? node.type_range : node.name_range;
                rows.push_back({
                    Kind::Control,
                    {id, name},
                    node.id,
                    node.type,
                    node.name.empty() ? node.type : node.name
                });
                for (const auto &property : node.properties)
                {
                    auto range = property.value;
                    rows.push_back({
                        Kind::Property,
                        {id, range},
                        node.id,
                        node.type + "." + property.name,
                        property.name,
                        {},
                        property.declaration
                    });
                    for (const auto &ref : node.references)
                    {
                        if (ref.expression.begin < range.begin || ref.expression.end > range.end || ref.deferred)
                        {
                            continue;
                        }
                        auto path = slice(ref.expression);
                        if (path.starts_with("model.") && !path.contains('('))
                        {
                            rows.push_back({
                                Kind::Model,
                                {id, ref.expression},
                                node.id,
                                str(path),
                                str(path)
                            });
                        }
                    }
                    if (calls)
                    {
                        auto it = std::ranges::lower_bound(*calls, range.begin, {}, &I18n::SourceCall::begin);
                        for (; it != calls->end() && it->end <= range.end; ++it)
                        {
                            rows.push_back({
                                Kind::Translation,
                                {id, {it->begin, it->end}},
                                node.id,
                                {},
                                it->source.text,
                                it->source
                            });
                        }
                    }
                    for (auto it = std::ranges::lower_bound(resources, range.begin, {},
                                                            [](const auto &use)
                                                            {
                                                                return use.call.begin;
                                                            });
                         it != resources.end() && it->call.end <= range.end;
                         ++it)
                    {
                        rows.push_back({
                            Kind::Resource,
                            {id, it->call},
                            node.id,
                            it->key,
                            it->key
                        });
                    }
                }
            }
        }
        return result;
    }

    static Result<Value> scalar_value(NativeDesigner::SourceFile session, const Json &item, const str &group,
                                      const str &key)
    {
        const auto &text = session.document()->text();
        if (item.is_structured() || item.is_null())
        {
            return invalid("只支持标量配置");
        }
        size_t begin = item.start_pos(), end = item.end_pos();
        if (end > text.size() || begin >= end)
        {
            return invalid("无法定位配置值");
        }
        // Escaped strings can have more bytes on disk than in the decoded JSON value.
        if (item.is_string())
        {
            begin = end - 1;
            while (begin > 0)
            {
                if (text[--begin] != '"')
                {
                    continue;
                }
                size_t slash = begin;
                while (slash && text[slash - 1] == '\\')
                {
                    --slash;
                }
                if ((begin - slash) % 2 == 0)
                {
                    break;
                }
            }
        }
        auto token = text.substr(begin, end - begin);
        if (Json::parse(token, nullptr, false) != item)
        {
            return invalid("配置位置不匹配");
        }
        auto line = 1 + std::count(text.begin(), text.begin() + begin, '\n');
        return Value {
            std::format("{}:{}    {}.{}", session.path()->filename(), line, group, key),
            token,
            true,
            std::move(session),
            {begin, end},
            group + "." + key
        };
    }

    Result<Value> theme_value(const fs::path &root, const fs::path &relative, const str &group, const str &key)
    {
        auto path = local(root, relative);
        if (!path)
        {
            return std::unexpected(path.error());
        }
        auto session = NativeDesigner::SourceFile::open(*path);
        if (!session)
        {
            return std::unexpected(session.error());
        }
        auto data = parse_object(session->document()->text());
        if (!data || !data->contains(group) || !data->at(group).contains(key))
        {
            return invalid("主题内容已变化");
        }
        return scalar_value(std::move(*session), data->at(group).at(key), group, key);
    }

    Result<Value> lookup(const Index &index, const Field &field, const fs::path &root, std::optional<bool> night,
                         const std::optional<str> &language, bool default_dark)
    {
        const auto &doc   = *index.files[field.site.file].session.document();
        const auto  range = field.site.range;
        if (field.kind == Kind::Control)
        {
            const auto &node = doc.snapshot()->nodes.at(field.node - 1);
            return Value {field.title, std::format("{}    ·    {} 个属性", node.type, node.properties.size()), false};
        }
        if (field.kind == Kind::Property)
        {
            const auto &node       = doc.snapshot()->nodes.at(field.node - 1);
            auto        type       = describe_ui_control(TypeDB::instance().snapshot(), node.type);
            auto        name       = field.key.substr(node.type.size() + 1);
            bool        writable   = !node.dynamic && type &&
                                     std::ranges::any_of(type->properties,
                                                         [&](const auto &p)
                                                         {
                                                    return p.name == name && p.writable;
                                                         }) &&
                                     std::ranges::count(node.properties, name, &UiSourceProperty::name) == 1;
            auto        expression = doc.text().substr(range.begin, range.end - range.begin);
            if (expression.find_first_of("\r\n") != str::npos)
            {
                writable   = false;
                expression = "多行表达式，请在源码中编辑";
            }
            Value result {field.key, std::move(expression), writable};
            if (type)
            {
                auto property = std::ranges::find(type->properties, name, &UiPropertyInfo::name);
                if (property != type->properties.end() && property->value_type)
                {
                    auto type_name = str(property->value_type->name());
                    result.caption = field.key + "   ·   " + type_name.substr(type_name.find_last_of(".:") + 1);
                }
            }
            return result;
        }
        fs::path entry = fs::path(std::u8string(index.files[0].name.begin(), index.files[0].name.end()));
        entry.replace_extension(".preview.json");
        auto path = local(root, entry);
        if (!path)
        {
            return invalid("找不到项目内的预览配置");
        }
        auto session = NativeDesigner::SourceFile::open(*path);
        if (!session)
        {
            return std::unexpected(session.error());
        }
        const auto &text = session->document()->text();
        if (text.size() > 128 * 1024)
        {
            return invalid("预览配置超过 128 KiB");
        }
        auto config = parse(text);
        if (!config)
        {
            return std::unexpected(config.error());
        }
        if (field.message)
        {
            if (!config->contains("definitions"))
            {
                return invalid("未设置翻译基础清单 definitions");
            }
            auto definition_path = local(root, config->at("definitions").get<fs::path>());
            if (!definition_path)
            {
                return std::unexpected(definition_path.error());
            }
            auto original = read_ui_source_file(*definition_path);
            if (!original)
            {
                return std::unexpected(original.error());
            }
            auto base = I18n::load_definitions(std::as_bytes(std::span(original->text)));
            if (!base)
            {
                return std::unexpected(base.error());
            }
            auto source     = *field.message;
            source.context  = config->value("context", str {});
            auto message    = I18n::source_message((*base)->domain(), std::move(source));
            auto definition = (*base)->find(message.id);
            if (!definition || definition->signature() != message.signature)
            {
                return invalid("翻译定义未同步，请运行 simple-i18n scan");
            }
            auto  definitions = Json::parse(original->text, nullptr, false);
            auto  offset      = definitions.at("messages").at(message.id).start_pos();
            auto  line        = 1 + std::count(original->text.begin(), original->text.begin() + offset, '\n');
            Value result {std::format("{}:{}    {}", config->at("definitions").get<str>(), line, message.domain),
                          message.id};
            result.caption = "原文    " + field.message->text;
            use_compiled(*config,
                         root,
                         fs::path(std::u8string(index.files[0].name.begin(), index.files[0].name.end())));
            if (config->contains("catalog"))
            {
                auto catalog_path = local(root, config->at("catalog").get<fs::path>());
                if (!catalog_path)
                {
                    return std::unexpected(catalog_path.error());
                }
                auto translated = read_ui_source_file(*catalog_path);
                if (!translated)
                {
                    return std::unexpected(translated.error());
                }
                auto catalog = I18n::load_catalog(std::as_bytes(std::span(translated->text)), **base);
                if (!catalog)
                {
                    return std::unexpected(catalog.error());
                }
                result.caption = "缺少译文    " + field.message->text;
                auto data      = Json::parse(translated->text, nullptr, false);
                for (const auto &item : data.at("messages"))
                {
                    if (item.at("id") != message.id)
                    {
                        continue;
                    }
                    result.caption = (*catalog)->locale();
                    for (auto &form : item.at("forms"))
                    {
                        result.caption += "    " + form.get<str>();
                    }
                    result.location += "    " + result.caption;
                    break;
                }
            }
            return result;
        }
        const str group = field.kind == Kind::Model ? "sample" : "resources";
        auto      key   = field.kind == Kind::Model ? field.key.substr(6) : field.key;
        if (!config->contains(group) || !config->at(group).contains(key))
        {
            if (field.kind == Kind::Resource)
            {
                const auto locale   = language.value_or(config->value("language", str("en")));
                const bool dark     = night.value_or(config->value("dark", default_dark));
                auto       resolved = resources(root, *config, locale, dark);
                if (!resolved)
                {
                    return std::unexpected(resolved.error());
                }
                if (resolved->contains(key))
                {
                    auto caption = key + (dark ? " · 深色 · " : " · 浅色 · ") + locale;
                    return Value {caption, resolved->at(key).dump(), false};
                }
            }
            return invalid("未配置 " + group + "." + key);
        }
        return scalar_value(std::move(*session), config->at(group).at(key), group, key);
    }

    Status save_value(Value &value, const fs::path &root, str text)
    {
        auto &file    = *value.profile;
        auto &doc     = *file.document();
        auto  path    = file.path()->get_relative_path(Path {root.native()});
        auto  checked = local(root, fs::path(std::u8string(path.begin(), path.end())));
        if (!checked || *checked != *file.path())
        {
            return invalid("配置文件路径已变化");
        }
        auto scalar = Json::parse(text, nullptr, false);
        if (scalar.is_discarded() || scalar.is_structured() || scalar.is_null())
        {
            return invalid("请输入一个 JSON 标量，字符串需加双引号");
        }
        if (value.caption.starts_with("assets."))
        {
            if (!scalar.is_string() || !local(root, scalar.get<fs::path>()))
            {
                return invalid("请指定项目内已有资源");
            }
        }
        if (value.caption.starts_with("light.") || value.caption.starts_with("dark."))
        {
            auto old = Json::parse(value.text);
            if (!(old.is_number() && scalar.is_number()) && old.type() != scalar.type())
            {
                return invalid("请保持主题值类型");
            }
        }
        auto candidate = doc.text();
        candidate.replace(value.range.begin, value.range.end - value.range.begin, text);
        if (candidate.size() > 128 * 1024)
        {
            return invalid("预览配置超过 128 KiB");
        }
        auto config = parse_object(candidate);
        if (!config)
        {
            return std::unexpected(config.error());
        }
        NativeDesigner::PreviewSettingsInput input;
        model_resources(input, *config);
        auto settings = NativeDesigner::parse_preview_settings(input);
        if (!settings)
        {
            return std::unexpected(settings.error());
        }
        UiSourceReplacement change {value.range, value.text, std::move(text)};
        if (auto changed = doc.apply(doc.revision(), {&change, 1}); !changed)
        {
            return changed;
        }
        auto outcome = file.save_current();
        if (!outcome.published())
        {
            doc.discard_changes();
        }
        if (!outcome.succeeded())
        {
            return invalid(outcome.published() ? "配置已写入，未确认持久化"
                           : outcome.error && outcome.error->kind == ErrorKind::ExternalModification
                               ? "配置已被外部修改，未覆盖"
                               : "无法保存配置");
        }
        return {};
    }

    Status edit_property(UiSourceBuffer &doc, u64 revision, const Field &field, str expression)
    {
        auto source = doc.snapshot();
        if (!source || revision != doc.revision())
        {
            return invalid("源码已变化，请重新选择");
        }
        auto name   = field.key.substr(source->nodes.at(field.node - 1).type.size() + 1);
        auto types  = TypeDB::instance().snapshot();
        auto parsed = UiDocument::parse("component Check { Panel { Value: " + expression + "; } }");
        if (!parsed)
        {
            return std::unexpected(parsed.error());
        }
        const auto &nodes = parsed->source_snapshot()->nodes;
        if (nodes.size() == 1 && nodes.front().properties.size() == 1 && nodes.front().properties.front().literal)
        {
            return doc.set_literal(types, revision, field.node, name, std::move(expression), true);
        }
        return doc.set_expression(types, revision, field.node, name, std::move(expression), true);
    }
} // namespace StudioProject
