#include <libsimple/native_gui/ui_document.hpp>
#include "widgets.hpp"
#include "assistant_ipc.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/native_gui/ui_source.hpp>
#include <nlohmann/json.hpp>
#include <iostream>
using namespace StudioUi;
using Json = nlohmann::json;

// Use the same parser as the canvas. Offsets in this protocol are original UTF-8 bytes.
int main()
try
{
    take(register_ui_controls());
    auto types = TypeDB::instance().snapshot();
    Json request;
    std::cin >> request;
    Json result = Json::object();
    if (request.contains("workbench"))
    {
        using namespace StudioProject::Assistant;
        auto dir      = take(ProcessRuntimeDirectory::open(
            {application(std::filesystem::u8path(request.at("workbench").get<str>())), false}));
        auto desc     = take(discover_ipc_endpoint(dir, "workbench"));
        auto deadline = SteadyClock::now() + std::chrono::seconds(3);
        auto channel  = take(IpcMessageChannel::create(take(connect_ipc_endpoint(desc, dir, deadline)), limits));
        take(channel.client_handshake(
            {protocol, 1, 1, desc.endpoint_id, Process::identity().value_or(ProcessIdentity {}), {}, limit}, deadline));
        auto session = take(IpcRequestSession::create_client(std::move(channel)));
        auto scope =
            Json {
                {"scope", request.at("scope")},
                {"inspect", request.value("inspect", true)},
                {"diagnose", request.value("diagnose", false)}
        }
                .dump();
        auto reply   = take(session.request({scope.begin(), scope.end()}, deadline));
        if (reply.status != IpcRequestStatus::Success)
        {
            return 1;
        }
        std::cout << str(reply.payload.begin(), reply.payload.end()) << std::endl;
        return 0;
    }
    if (request.value("catalog", false))
    {
        constexpr const char *shapes[] = {"Unknown", "None", "Single", "Sequence"};
        constexpr const char *kinds[]  = {"Styled", "Direct", "Attached"};
        for (auto &name : ui_control_names(types))
        {
            auto  info = take(describe_ui_control(types, name));
            auto &item = result[name];
            item       = {
                {"content",    shapes[static_cast<unsigned>(info.content_shape)]},
                {"events",     info.events                                      },
                {"properties", Json::object()                                   }
            };
            if (info.item_type)
            {
                item["child"] = info.item_type->name();
            }
            if (info.item_limit)
            {
                item["limit"] = info.item_limit;
            }
            for (const auto &p : info.properties)
            {
                auto &prop = item["properties"][p.name];
                prop       = {
                    {"type",     p.value_type ? str(p.value_type->name()) : ""},
                    {"owner",    p.declaring_type                             },
                    {"writable", p.writable                                   },
                    {"kind",     kinds[static_cast<unsigned>(p.kind)]         }
                };
                if (p.default_value)
                {
                    const auto emit = [&]<class T>()
                    {
                        if (auto value = p.default_value->try_get<const T>())
                        {
                            prop["default"] = *value;
                        }
                    };
                    emit.operator()<bool>();
                    emit.operator()<int>();
                    emit.operator()<unsigned>();
                    emit.operator()<float>();
                    emit.operator()<double>();
                    emit.operator()<str>();
                }
            }
        }
        std::cout << result.dump() << std::endl;
        return 0;
    }
    for (auto &[path, text] : request.at("pages").items())
    {
        auto doc      = take(UiSourceBuffer::create(text.get<str>(), path));
        auto snapshot = doc->snapshot();
        if (!snapshot)
        {
            throw std::runtime_error(doc->error()->describe());
        }
        auto &page = result[path];
        page       = {
            {"definitions", Json::array()},
            {"references",  Json::array()},
            {"tokens",      Json::array()},
            {"imports",     Json::array()},
            {"fixes",       Json::array()}
        };
        for (auto &decl : snapshot->imports)
        {
            page["imports"].push_back(decl.path);
        }
        for (auto &def : snapshot->components)
        {
            page["definitions"].push_back({def.name, def.name_range.begin, def.name_range.end});
        }
        if (request.value("details", false))
        {
            auto       &nodes = page["nodes"] = Json::array();
            auto       &styles = page["styles"] = Json::array();
            const auto &source                  = doc->text();
            auto        slice                   = [&](UiSourceRange range)
            {
                return source.substr(range.begin, range.end - range.begin);
            };
            for (const auto &node : snapshot->nodes)
            {
                Json info = {
                    {"id",        node.id               },
                    {"parent",    node.parent           },
                    {"component", node.component        },
                    {"type",      node.type             },
                    {"name",      node.name             },
                    {"byte",      node.declaration.begin},
                    {"dynamic",   node.dynamic          }
                };
                for (const auto &prop : node.properties)
                {
                    info["properties"].push_back({
                        {"name",    prop.name        },
                        {"value",   slice(prop.value)},
                        {"literal", prop.literal     }
                    });
                }
                for (const auto &event : node.events)
                {
                    info["events"].push_back(slice(event.declaration));
                }
                nodes.push_back(std::move(info));
            }
            for (const auto &style : snapshot->styles)
            {
                styles.push_back({
                    {"name",      style.name            },
                    {"component", style.component       },
                    {"ambiguous", style.ambiguous       },
                    {"byte",      style.name_range.begin},
                    {"body",      slice(style.body)     }
                });
            }
        }
        for (auto &token : doc->tokens())
        {
            page["tokens"].push_back({token.range.begin, token.range.end, static_cast<int>(token.kind)});
        }
        for (auto &node : snapshot->nodes)
        {
            if (node.type.empty())
            {
                continue;
            }
            page["references"].push_back({node.type, node.type_range.begin, node.type_range.end, node.name});
            if (auto info = describe_ui_control(types, node.type))
            {
                for (auto &prop : node.properties)
                {
                    if (!prop.literal)
                    {
                        continue;
                    }
                    auto read = doc->read_literal(types, doc->revision(), node.id, prop.name);
                    if (read || read.error().kind == ErrorKind::ReadOnly || read.error().kind == ErrorKind::NotFound)
                    {
                        continue;
                    }
                    page["fixes"].push_back({node.type + "." + prop.name, prop.declaration.begin, prop.declaration.end,
                                             read.error().message});
                }
            }
        }
        if (request.contains("rename") && describe_ui_control(types, request["rename"].get<str>()))
        {
            throw std::runtime_error("名称与内建控件冲突");
        }
        if (request.value("page", str {}) == path && request.contains("button"))
        {
            size_t id = 0;
            for (auto &node : snapshot->nodes)
            {
                if (node.type == "Button" && node.name == request.at("button").get<str>() && !node.dynamic)
                {
                    if (id)
                    {
                        throw std::runtime_error("按钮名称不唯一");
                    }
                    id = node.id;
                }
            }
            if (!id)
            {
                throw std::runtime_error("请选择具名静态 Button");
            }
            take(doc->set_event(types, doc->revision(), id, "Click",
                                "script." + request.at("method").get<std::string>() + "()", false));
            page["changed"] = doc->text();
        }
    }
    std::cout << result.dump() << std::endl;
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << std::endl;
    return 1;
}
