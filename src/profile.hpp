#pragma once
#include <libsimple/native_gui/preview_settings.hpp>
#include <libsimple/core/i18n/resources.hpp>
#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <set>

namespace StudioProfile
{
    using namespace Simple;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;

    inline const std::map<str, str> sample_modes {
        {"",         "项目样本"      },
        {"empty",    "空列表"        },
        {"single",   "单条记录"      },
        {"many",     "滚动列表 50 行"},
        {"long",     "超长文本"      },
        {"missing",  "缺字段"        },
        {"loading",  "加载中"        },
        {"error",    "读取失败"      },
        {"readonly", "只读权限"      }
    };

    inline auto invalid(str why)
    {
        return std::unexpected(Error {ErrorKind::InvalidArgument, "studio.profile", 0, std::move(why)});
    }

    inline Result<Path> local(const fs::path &root, const fs::path &relative)
    {
        auto            path = root / relative;
        std::error_code ec;
        if (relative.empty() || relative.has_root_path() || *relative.begin() == ".." ||
            path != path.lexically_normal() || fs::canonical(path, ec) != path || !fs::is_regular_file(path, ec))
        {
            return invalid("需要项目内的普通文件：" + Path {relative.native()}.path());
        }
        return Path {path.native()};
    }

    inline Result<Json> parse_object(std::string_view text)
    {
        std::vector<std::set<str>> objects;
        bool                       duplicate = false;
        auto                       config    = Json::parse(
            text,
            [&](int, Json::parse_event_t event, Json &value)
            {
                using Event = Json::parse_event_t;
                if (event == Event::object_start)
                {
                    objects.emplace_back();
                }
                if (event == Event::key && !objects.back().insert(value.get<str>()).second)
                {
                    duplicate = true;
                }
                if (event == Event::object_end)
                {
                    objects.pop_back();
                }
                return true;
            },
            false);
        if (!config.is_object() || duplicate)
        {
            return invalid("预览配置需要有效的 JSON 对象，键名不能重复");
        }
        return config;
    }

    inline Result<Json> parse(std::string_view text)
    {
        auto parsed = parse_object(text);
        if (!parsed)
        {
            return parsed;
        }
        auto &config = *parsed;
        if (config.contains("design_sample") &&
            (!config["design_sample"].is_string() || !sample_modes.contains(config["design_sample"].get<str>())))
        {
            return invalid("design_sample 需要受支持的设计数据场景");
        }
        for (auto key : {"resources", "sample", "alternate", "bindings", "languages"})
        {
            if (config.contains(key) && !config[key].is_object())
            {
                return invalid(str(key) + " 需要 JSON 对象");
            }
        }
        if (config.contains("sample") && config["sample"].contains("items") &&
            (!config["sample"]["items"].is_array() ||
             !std::ranges::all_of(config["sample"]["items"],
                                  [](const Json &item)
                                  {
                                      return item.is_object() &&
                                             (!item.contains("key") || item.at("key").is_string()) &&
                                             (!item.contains("title") || item.at("title").is_string());
                                  })))
        {
            return invalid("sample.items 需要对象数组");
        }
        if (config.contains("dark") && !config["dark"].is_boolean())
        {
            return invalid("dark 需要布尔值");
        }
        for (auto key : {"language", "definitions", "catalog", "context", "translation_project", "theme"})
        {
            if (config.contains(key) && (!config[key].is_string() || config[key].get_ref<const str &>().contains('\0')))
            {
                return invalid(str(key) + " 需要有效字符串");
            }
        }
        if (config.contains("bindings"))
        {
            const auto &schema     = config.at("bindings");
            auto        valid_name = [](std::string_view name)
            {
                return !name.empty() &&
                       name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
                           str::npos &&
                       !(name.front() >= '0' && name.front() <= '9');
            };
            if ((schema.contains("commands") && !schema.at("commands").is_object()) ||
                (schema.contains("fields") && !schema.at("fields").is_object()) ||
                (schema.contains("root") && schema.at("root") != "model" && schema.at("root") != "script"))
            {
                return invalid("绑定描述需要 fields、commands 对象和受支持的模型根");
            }
            if (schema.contains("fields"))
            {
                for (const auto &[path, spec] : schema.at("fields").items())
                {
                    if ((!path.starts_with("script.") && !path.starts_with("model.")) || !spec.is_object() ||
                        !spec.contains("type") || !spec.at("type").is_string() ||
                        (spec.contains("writable") && !spec.at("writable").is_boolean()) ||
                        (spec.contains("setter") && !spec.at("setter").is_string()) ||
                        (spec.contains("label") && !spec.at("label").is_string()) ||
                        (spec.contains("role") && (spec.at("type") != "string" ||
                                                   (spec.at("role") != "selection" && spec.at("role") != "series"))) ||
                        (spec.contains("select") &&
                         (spec.at("type") != "items" || !spec.at("select").is_string() ||
                          !valid_name(spec.at("select").get_ref<const str &>()) || !schema.contains("commands") ||
                          !schema.at("commands").contains(spec.at("select").get<str>()) ||
                          schema.at("commands").at(spec.at("select").get<str>()) != Json::array({"string"}))) ||
                        (spec.contains("constraint") && !spec.at("constraint").is_string()))
                    {
                        return invalid("字段描述无效    " + path);
                    }
                    std::string_view rest(path);
                    for (;;)
                    {
                        auto dot = rest.find('.');
                        if (!valid_name(rest.substr(0, dot)))
                        {
                            return invalid("字段路径无效    " + path);
                        }
                        if (dot == str::npos)
                        {
                            break;
                        }
                        rest.remove_prefix(dot + 1);
                    }
                }
            }
            if (schema.contains("commands"))
            {
                for (const auto &[name, args] : schema.at("commands").items())
                {
                    if (!valid_name(name) || !args.is_array() ||
                        !std::ranges::all_of(args,
                                             [](const Json &arg)
                                             {
                                                 return arg.is_string();
                                             }))
                    {
                        return invalid("命令描述无效    " + name);
                    }
                }
            }
        }
        if (config.contains("catalog") && !config.contains("definitions"))
        {
            return invalid("翻译目录需要 definitions");
        }
        return parsed;
    }

    inline fs::path compiled_path(fs::path entry)
    {
        return fs::path("build-studio-i18n") / entry.replace_extension(".catalog.json");
    }

    inline void use_compiled(Json &config, const fs::path &root, const fs::path &entry)
    {
        if (config.contains("translation_project") && !config.contains("catalog") && local(root, compiled_path(entry)))
        {
            config["catalog"] = Path {compiled_path(entry).native()}.path();
        }
    }

    inline Result<Json> read(const fs::path &root, fs::path entry)
    {
        auto page = entry;
        entry.replace_extension(".preview.json");
        std::error_code ec;
        if (!fs::exists(root / entry, ec) && !ec)
        {
            return Json::object();
        }
        auto path = local(root, entry);
        if (!path || fs::file_size(root / entry, ec) > 128 * 1024)
        {
            return invalid("预览配置路径无效或超过 128 KiB");
        }
        auto read = NativeGui::read_ui_source_file(*path);
        if (!read)
        {
            return std::unexpected(read.error());
        }
        auto config = parse(read->text);
        if (config)
        {
            use_compiled(*config, root, page);
        }
        return config;
    }

    inline Result<std::shared_ptr<const I18n::DefinitionSet>> definitions(const fs::path &root, const Json &config)
    {
        auto path = local(root, config.at("definitions").get<fs::path>());
        if (!path)
        {
            return std::unexpected(path.error());
        }
        return I18n::load_definitions_file(*path);
    }

    inline Result<Json> read_theme(const fs::path &root, const fs::path &relative)
    {
        auto path = local(root, relative);
        if (!path)
        {
            return std::unexpected(path.error());
        }
        std::error_code ec;
        if (fs::file_size(root / relative, ec) > 128 * 1024)
        {
            return invalid("主题文件超过 128 KiB");
        }
        auto file = NativeGui::read_ui_source_file(*path);
        if (!file)
        {
            return std::unexpected(file.error());
        }
        auto theme = parse_object(file->text);
        if (!theme)
        {
            return theme;
        }
        for (auto mode : {"light", "dark", "assets"})
        {
            if (!theme->contains(mode) || !theme->at(mode).is_object())
            {
                return invalid(str("主题缺少 ") + mode);
            }
            for (auto &[key, value] : theme->at(mode).items())
            {
                if (key.empty() || value.is_structured() || value.is_null() ||
                    (str(mode) == "assets" && !value.is_string()))
                {
                    return invalid("主题值无效    " + key);
                }
            }
        }
        return theme;
    }

    inline Result<Json> resources(const fs::path &root, const Json &config, const str &language, bool dark)
    {
        Json result = Json::object();
        if (config.contains("theme"))
        {
            auto theme = read_theme(root, config.at("theme").get<fs::path>());
            if (!theme)
            {
                return std::unexpected(theme.error());
            }
            result = theme->at(dark ? "dark" : "light");
            for (auto &[key, file] : theme->at("assets").items())
            {
                auto asset = local(root, file.get<fs::path>());
                if (asset)
                {
                    result[key] = asset->to_string();
                }
            }
        }
        if (config.contains("languages"))
        {
            const auto &languages = config.at("languages");
            if (!languages.contains(language) || !languages.at(language).is_object())
            {
                return invalid("未配置语言    " + language);
            }
            result.update(languages.at(language));
        }
        result.update(config.value("resources", Json::object()));
        return result;
    }

    inline str binding_issue(const str &path, const Json &spec, const Json &values)
    {
        const auto &type = spec.at("type");
        if (!path.starts_with("script.") || type == "items")
        {
            return {};
        }
        if (!values.contains(path))
        {
            return "未配置对应的模拟资源";
        }
        const auto &sample = values.at(path);
        if ((type == "string" && !sample.is_string()) || (type == "number" && !sample.is_number()) ||
            (type == "bool" && !sample.is_boolean()))
        {
            return "模拟资源与字段类型不匹配";
        }
        return {};
    }

    inline void apply_sample(Json &config, const str &selected)
    {
        const auto mode = selected.empty() ? config.value("design_sample", str {}) : selected;
        if (mode.empty())
        {
            return;
        }
        if (mode == "readonly")
        {
            config["resources"]["script.canEdit"] = false;
            config["sample"]["enabled"]           = false;
            return;
        }
        if (mode == "loading" || mode == "error")
        {
            auto &values              = config["resources"];
            values["script.loading"]  = mode == "loading";
            values["script.message"]  = mode == "loading" ? "正在加载…" : "读取失败，请重试";
            config["sample"]["error"] = values["script.message"];
            if (mode == "loading")
            {
                config["sample"]["enabled"] = false;
            }
            return;
        }
        if (!config.contains("sample") || !config["sample"].contains("items"))
        {
            return;
        }
        auto &items = config["sample"]["items"];
        if (mode == "empty")
        {
            items = Json::array();
        }
        else if (mode == "single" && items.size() > 1)
        {
            items.erase(items.begin() + 1, items.end());
        }
        else if (mode == "missing")
        {
            for (auto &item : items)
            {
                for (auto field = item.begin(); field != item.end();)
                {
                    if (field.key() == "key")
                    {
                        ++field;
                    }
                    else
                    {
                        field = item.erase(field);
                    }
                }
            }
        }
        else if (mode == "long")
        {
            for (auto &item : items)
            {
                for (auto &[key, value] : item.items())
                {
                    if (key != "key" && value.is_string())
                    {
                        value =
                            value.get<str>() + "   ·   长文本与多语言排版检查   ·   Preview with a long description";
                    }
                }
            }
        }
        else if (mode == "many" && !items.empty())
        {
            auto original = items;
            items         = Json::array();
            for (int i = 0; i < 50; ++i)
            {
                auto item   = original[i % original.size()];
                item["key"] = std::to_string(i + 1);
                items.push_back(item);
            }
        }
    }

    inline void model_resources(NativeDesigner::PreviewSettingsInput &input, const Json &config)
    {
        input.resources = config.value("resources", Json::object()).dump();
        input.sample    = config.value("sample", Json::object()).dump();
        input.scenario  = config.contains("sample") ? "custom" : "empty";
    }
} // namespace StudioProfile
