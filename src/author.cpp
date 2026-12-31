#ifdef STUDIO_MARKDOWN_VIEW
#include <libsimple/native_gui/markdown_view.hpp>
#endif
#include <libsimple/native_gui/ui_document.hpp>
#include "widgets.hpp"
#include "assistant_ipc.hpp"
#include <libsimple/native_gui/ui_catalog.hpp>
#include <libsimple/native_gui/ui_source_query.hpp>
#include <nlohmann/json.hpp>
#include <iostream>
#include <libsimple/core/io/atomic_file_writer.hpp>
using namespace StudioUi;
using Json = nlohmann::json;

// Use the same parser as the canvas. Offsets in this protocol are original UTF-8 bytes.
int main()
try
{
    take(register_ui_controls());
#ifdef STUDIO_MARKDOWN_VIEW
    take(register_markdown_view());
#endif
    auto types = TypeDB::instance().snapshot();
    Json request;
    std::cin >> request;
    Json result = Json::object();
    if (request.contains("verify"))
    {
        const auto &input = request.at("verify");
        auto        read  = read_ui_source_file(Path {input.at("path").get<str>()});
        std::cout << Json({
                              {"verified", read && read->text == input.at("text").get<str>()}
        })
                         .dump()
                  << std::endl;
        return 0;
    }
    if (request.contains("publish"))
    {
        const auto &input    = request.at("publish");
        const auto  path     = Path {input.at("path").get<str>()};
        const auto  expected = input.at("before");
        if (input.at("after").is_null())
        {
            throw std::runtime_error("已发布的新文件不自动删除，请核对部分结果");
        }
        if (expected.is_null())
        {
            if (path.exists())
            {
                throw std::runtime_error("新建目标已存在");
            }
        }
        else if (take(read_ui_source_file(path)).text != expected.get<str>())
        {
            throw std::runtime_error("文件版本冲突");
        }
        if (expected.is_null())
        {
            std::filesystem::create_directories(std::filesystem::u8path(path.path()).parent_path());
        }
        AtomicWriteOptions options;
        options.durable = true;
        options.expectation =
            expected.is_null() ? FilePublishExpectation::expected_absent() : FilePublishExpectation::force();
        auto       writer = take(AtomicFileWriter::create(path, options));
        const auto text   = input.at("after").get<str>();
        take(writer.write({reinterpret_cast<const u8 *>(text.data()), text.size()}));
        const auto outcome = writer.commit();
        Json       report {
            {"published", outcome.published()},
            {"durable",   outcome.succeeded()},
            {"verified",  false              }
        };
        if (!outcome.succeeded())
        {
            report["error"] = outcome.error ? outcome.error->message : "文件发布未确认";
        }
        if (outcome.published())
        {
            auto read = read_ui_source_file(path);
            if (read && read->text == text)
            {
                report["verified"] = true;
            }
            else
            {
                report["error"] = read ? "写入后字节不匹配" : read.error().message;
            }
        }
        std::cout << report.dump() << std::endl;
        return 0;
    }
    if (request.contains("workbench"))
    {
        using namespace StudioProject::Assistant;
        auto dir  = take(ProcessRuntimeDirectory::open(
            {application(std::filesystem::u8path(request.at("workbench").get<str>())), false}));
        auto desc = take(discover_ipc_endpoint(dir, "workbench"));
        if (request.contains("expected_endpoint") && request.at("expected_endpoint") != Json(desc.endpoint_id).dump())
        {
            throw std::runtime_error("工作台实例已更换，请重新查询并生成候选");
        }
        auto deadline = SteadyClock::now() + std::chrono::seconds(3);
        auto channel  = take(IpcMessageChannel::create(take(connect_ipc_endpoint(desc, dir, deadline)), limits));
        take(channel.client_handshake(
            {protocol, 1, 1, desc.endpoint_id, Process::identity().value_or(ProcessIdentity {}), {}, limit}, deadline));
        auto session = take(IpcRequestSession::create_client(std::move(channel)));
        auto scope =
            Json {
                {"scope", request.at("scope")},
                {"inspect", request.value("inspect", true)},
                {"diagnose", request.value("diagnose", false)},
                {"refresh_files", request.value("refresh_files", false)},
                {"capture", request.value("capture", "")},
                {"candidate", request.value("candidate", Json::object())}
        }
                .dump();
        auto reply = take(session.request({scope.begin(), scope.end()}, deadline));
        if (reply.status != IpcRequestStatus::Success)
        {
            return 1;
        }
        auto snapshot        = Json::parse(reply.payload.begin(), reply.payload.end());
        snapshot["endpoint"] = Json(desc.endpoint_id).dump();
        std::cout << snapshot.dump() << std::endl;
        return 0;
    }
    std::vector<std::shared_ptr<const UiSourceSnapshot>> pages;
    std::map<str, str>                                   keys;
    for (auto &[path, text] : request.at("pages").items())
    {
        auto doc      = take(UiSourceBuffer::create(text.get<str>(), path));
        auto snapshot = doc->snapshot();
        if (!snapshot)
        {
            if (request.value("skip_invalid", false))
            {
                continue;
            }
            throw std::runtime_error(doc->error()->describe());
        }
        pages.push_back(snapshot);
        auto key = std::filesystem::u8path(path).lexically_normal().generic_u8string();
        if (!keys.emplace(str(key.begin(), key.end()), path).second)
        {
            throw std::runtime_error("重复的页面路径");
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
    auto scopes = take(query_ui_components(pages,
                                           [&](const UiSourceSnapshot &source, const UiSourceImport &entry)
                                           {
                                               auto key   = (std::filesystem::u8path(source.file).parent_path() /
                                                             std::filesystem::u8path(entry.path))
                                                                .lexically_normal()
                                                                .generic_u8string();
                                               auto name  = str(key.begin(), key.end());
                                               auto found = keys.find(name);
                                               return found == keys.end() ? name : found->second;
                                           }));
    for (size_t i = 0; i < pages.size(); ++i)
    {
        auto &page         = result[pages[i]->file];
        auto &scope        = scopes[i];
        page["missing"]    = scope.missing;
        page["candidates"] = Json::object();
        for (auto index : scope.visible)
        {
            page["visible"].push_back(pages[index]->file);
        }
        for (const auto &[node, candidates] : scope.references)
        {
            const auto &ref       = pages[i]->nodes[node - 1];
            auto       &locations = page["candidates"][std::to_string(ref.type_range.begin)];
            for (const auto &candidate : candidates)
            {
                locations.push_back(pages[candidate.document]->file);
            }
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
