#include "workbench.hpp"
#include <libsimple/core/io/atomic_file_writer.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>

namespace StudioProject
{
    using namespace StudioUi;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;

    void Workspace::load()
    {
        const auto data = Json::parse(std::ifstream(file));
        if (data.at("format") != "simple-studio.workspace")
        {
            throw std::runtime_error("无法识别工作区文件");
        }
        auto path = [&](const char *key)
        {
            auto utf8 = data.at(key).get<str>();
            return fs::path(std::u8string(utf8.begin(), utf8.end())).string();
        };
        project   = path("project");
        entry     = path("entry");
        host      = path("host");
        candidate = path("candidate");
        light     = data.at("light").get<bool>();
        active    = data.at("active").get<str>();
        documents = data.at("documents").get<std::vector<str>>();
        layout    = take(parse_dock_workspace(data.at("layout").dump()));
    }

    void Workbench::save_workspace(const Workspace &settings)
    {
        auto state = workspace->snapshot();
        if (!state)
        {
            std::cerr << state.error().describe() << '\n';
            return;
        }
        auto layout = serialize_dock_workspace(*state);
        if (!layout)
        {
            std::cerr << layout.error().describe() << '\n';
            return;
        }
        std::vector<str> opened;
        for (auto &[id, tab] : tabs)
        {
            opened.push_back(index.files[id].name);
        }
        Json data = {
            {"format",    "simple-studio.workspace"                                         },
            {"project",   Path {root.native()}.path()                                       },
            {"entry",     Path {entry.native()}.path()                                      },
            {"light",     !dark                                                             },
            {"host",      settings.host.empty() ? str {} : preview_host.path()              },
            {"candidate", run_session ? Path {run_session->profile.native()}.path() : str {}},
            {"active",    active ? index.files[*active].name : str {}                       },
            {"documents", opened                                                            },
            {"layout",    Json::parse(*layout)                                              }
        };
        auto text   = data.dump(2) + "\n";
        auto writer = AtomicFileWriter::create(Path {settings.file.native()});
        if (!writer)
        {
            std::cerr << writer.error().describe() << '\n';
            return;
        }
        if (auto result = writer->write({reinterpret_cast<const u8 *>(text.data()), text.size()}); !result)
        {
            std::cerr << result.error().describe() << '\n';
            return;
        }
        auto outcome = writer->commit();
        if (!outcome.succeeded())
        {
            std::cerr << outcome.error->describe() << '\n';
        }
    }
} // namespace StudioProject
