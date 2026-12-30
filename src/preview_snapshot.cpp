#include "preview_snapshot.hpp"
#include "profile.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/core/io/versioned_paged_file_reader.hpp>
#include <libsimple/core/os/process.hpp>
#include <libsimple/platform/system_font.hpp>
#include <fstream>
#include <thread>
#include <format>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;
    using Json   = nlohmann::json;
    using namespace std::chrono_literals;

    fs::path static_preview_host()
    {
        const fs::path current {take(current_module_path()).path()};
        return current.parent_path() / ("simple-studio-preview" + current.extension().string());
    }

    FrozenPreview::~FrozenPreview()
    {
        std::error_code ec;
        fs::remove_all(directory, ec);
    }

    static void copy_preview_file(const fs::path &input, const fs::path &output, FrozenPreview &artifacts,
                                  size_t &total, StopToken stop)
    {
        auto       reader = take(VersionedPagedFileReader::open(Path {input.native()}));
        const auto size   = reader.observation_at_open().size;
        if (size > 32 * 1024 * 1024 || total + size > 64 * 1024 * 1024)
        {
            throw std::runtime_error("审阅依赖超过64MiB，请缩小资源范围");
        }
        auto session = take(
            reader.begin_session({}, {.max_single_read_bytes = size_t(std::max<u64>(1, std::min<u64>(65536, size))),
                                      .max_total_read_bytes  = std::max<u64>(1, size),
                                      .stop                  = stop,
                                      .cache_policy          = PagedReadCachePolicy::Bypass}));
        fs::create_directories(output.parent_path());
        std::ofstream                stream(output, std::ios::binary);
        std::array<std::byte, 65536> buffer;
        for (u64 offset = 0; offset < size;)
        {
            const auto count =
                take(session.read_at(offset, std::span(buffer).first(std::min<u64>(buffer.size(), size - offset))));
            if (!count)
            {
                throw std::runtime_error("审阅依赖读取提前结束");
            }
            stream.write(reinterpret_cast<const char *>(buffer.data()), count);
            offset += count;
        }
        stream.close();
        if (!stream)
        {
            throw std::runtime_error("无法写入冻结资源");
        }
        artifacts.dependencies.emplace(input, take(session.complete()).validated_observation);
        total += size;
    }

    Json render_static_preview(const fs::path &executable, const fs::path &snapshot, const fs::path &output,
                               const str &page, const str &component, bool software, StopToken stop,
                               const fs::path &profile, float scale, size_t output_budget)
    {
        if (stop.stop_requested())
        {
            throw std::runtime_error("静态预览已取消");
        }
        SubProcessOptions options;
        options.executable = Path {executable.native()};
        options.arguments  = {"--snapshot", snapshot.string(), "--project", snapshot.string(), "--entry",
                              page,         "--component",     component,   "--review-export", output.string()};
        if (!profile.empty())
        {
            options.arguments.push_back("--scene-profile");
            options.arguments.push_back(fs::canonical(profile).string());
            options.arguments.push_back("--review-budget");
            options.arguments.push_back(std::to_string(output_budget ? output_budget : 80 * 1024 * 1024));
        }
        options.arguments.push_back("--canvas-scale");
        options.arguments.push_back(std::format("{}", scale));
        if (software)
        {
            options.arguments.push_back("--software");
        }
        options.stdin_mode  = SubProcessStreamMode::Null;
        options.stdout_mode = options.stderr_mode = SubProcessStreamMode::Pipe;
        SubProcess process;
        take(process.start(std::move(options)));
        const auto deadline = SteadyClock::now() + 17s;
        str        transcript;
        for (;;)
        {
            if (stop.stop_requested() || SteadyClock::now() >= deadline)
            {
                (void)process.kill();
                (void)process.wait_until(SteadyClock::now() + 1s);
                throw std::runtime_error(stop.stop_requested() ? "审阅已取消" : "审阅worker超时");
            }
            for (bool error : {false, true})
            {
                std::array<u8, 4096> bytes;
                auto                 count = error ? process.read_stderr(bytes, SteadyClock::now())
                                                   : process.read_stdout(bytes, SteadyClock::now());
                if (count && *count)
                {
                    transcript.append(reinterpret_cast<const char *>(bytes.data()), *count);
                }
                if (transcript.size() > 8192)
                {
                    transcript.erase(0, transcript.size() - 8192);
                }
            }
            auto exit = take(process.poll());
            if (exit)
            {
                if (!exit->succeeded())
                {
                    const auto error = transcript.rfind("ERROR ");
                    throw std::runtime_error(
                        "候选渲染失败：" +
                        (error == str::npos ? transcript.substr(transcript.size() > 512 ? transcript.size() - 512 : 0)
                                            : transcript.substr(error + 6)));
                }
                break;
            }
            std::this_thread::sleep_for(15ms);
        }
        if (fs::file_size(output / "view.json") > 4 * 1024 * 1024 ||
            fs::file_size(output / "canvas.png") > 32 * 1024 * 1024)
        {
            throw std::runtime_error("静态预览产物超过预算");
        }
        std::ifstream stream(output / "view.json");
        Json          result;
        if (!stream || !(stream >> result) || !fs::is_regular_file(output / "canvas.png"))
        {
            throw std::runtime_error("候选渲染产物不完整");
        }
        return result;
    }

    void freeze_preview(const fs::path &root, FrozenPreview &snapshot,
                        std::vector<std::pair<str, str>> additional_imports, StopToken stop, size_t max_gui_bytes)
    {
        const auto &base   = snapshot.content;
        auto       &before = snapshot.sources;
        auto       &config = snapshot.config;
        fs::create_directories(base);
        size_t bytes = 0;
        // Profile resources are frozen once, then both sides consume the exact same bytes.
        for (fs::recursive_directory_iterator it(root), end; it != end; ++it)
        {
            if (stop.stop_requested())
            {
                throw std::runtime_error("冻结已取消");
            }
            const auto name = it->path().filename().string();
            if (it->is_symlink())
            {
                if (it->is_directory())
                {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (it->is_directory())
            {
                if (it.depth() >= 12 || name.starts_with('.') || name.starts_with("build") || name == "node_modules" ||
                    name == "__pycache__")
                {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (!it->is_regular_file())
            {
                continue;
            }
            const auto                 extension = it->path().extension().string();
            static const std::set<str> resources {".json", ".png", ".jpg", ".jpeg", ".webp", ".svg", ".gif",
                                                  ".ico",  ".bmp", ".ttf", ".otf",  ".mo",   ".po",  ".pot"};
            if (!resources.contains(extension))
            {
                continue;
            }
            auto relative = it->path().lexically_relative(root);
            copy_preview_file(it->path(), base / relative, snapshot, bytes, stop);
        }
        if (config.contains("theme"))
        {
            auto theme = take(StudioProfile::read_theme(root, config.at("theme").get<fs::path>()));
            for (const auto &[key, value] : theme.at("assets").items())
            {
                auto relative = value.get<fs::path>();
                auto source   = take(StudioProfile::local(root, relative));
                if (!fs::exists(base / relative))
                {
                    copy_preview_file(fs::path(source.path()), base / relative, snapshot, bytes, stop);
                }
            }
        }
        for (const auto key : {"catalog", "definitions", "font_file", "theme"})
        {
            if (!config.contains(key))
            {
                continue;
            }
            const auto relative = config.at(key).get<fs::path>();
            const auto source   = take(StudioProfile::local(root, relative));
            if (!fs::exists(base / relative))
            {
                copy_preview_file(fs::path(source.path()), base / relative, snapshot, bytes, stop);
            }
        }
        size_t source_bytes = 0;
        for (const auto &[name, text] : before)
        {
            source_bytes += text.size();
        }
        for (const auto &[name, text] : additional_imports)
        {
            source_bytes += text.size();
        }
        if (max_gui_bytes && source_bytes > max_gui_bytes)
        {
            throw std::runtime_error("GUI源码超过8MiB");
        }
        std::map<str, str> graph = before;
        for (const auto &[name, text] : additional_imports)
        {
            graph[name] = text;
        }
        std::vector<std::pair<str, str>> pending;
        for (const auto &[name, text] : before)
        {
            pending.emplace_back(name, text);
        }
        for (const auto &[name, text] : additional_imports)
        {
            pending.emplace_back(name, text);
        }
        std::set<str> loaded;
        for (const auto &[name, text] : graph)
        {
            loaded.insert(name);
        }
        if (loaded.size() > 65)
        {
            throw std::runtime_error("GUI文件超过65份");
        }
        for (size_t cursor = 0; cursor < pending.size(); ++cursor)
        {
            if (stop.stop_requested())
            {
                throw std::runtime_error("冻结已取消");
            }
            const auto [name, text] = pending[cursor];
            const auto document     = take(UiSourceBuffer::create(text, name));
            if (!document->snapshot())
            {
                throw std::runtime_error("导入图有语法错误：" + name);
            }
            for (const auto &import : document->snapshot()->imports)
            {
                const auto relative = (fs::u8path(name).parent_path() / fs::u8path(import.path)).lexically_normal();
                const auto key      = relative.generic_string();
                if (!loaded.insert(key).second)
                {
                    continue;
                }
                if (loaded.size() > 65)
                {
                    throw std::runtime_error("导入文件超过65份");
                }
                const auto path = take(StudioProfile::local(root, relative));
                const auto read = take(read_ui_source_file(path));
                snapshot.dependencies.emplace(fs::path(path.path()), read.observation);
                source_bytes += read.text.size();
                if (max_gui_bytes && source_bytes > max_gui_bytes)
                {
                    throw std::runtime_error("GUI源码超过8MiB");
                }
                before[key]                    = read.text;
                snapshot.gui_dependencies[key] = read.text;
                pending.emplace_back(key, read.text);
            }
        }
        const auto family = config.value("font_family", Simple::NativeDesigner::PreviewSettingsInput {}.font_family);
        if (!config.contains("font_file"))
        {
            const auto font = take(resolve_system_font(family, U"0Aa"));
            copy_preview_file(fs::path(font.path.path()), base / ".review-font.ttf", snapshot, bytes, stop);
            config["font_file"]  = ".review-font.ttf";
            config["face_index"] = font.face_index;
        }
        size_t gui_bytes = 0;
        for (const auto &[name, text] : before)
        {
            if (stop.stop_requested())
            {
                throw std::runtime_error("冻结已取消");
            }
            gui_bytes += text.size();
            if (max_gui_bytes && gui_bytes > max_gui_bytes)
            {
                throw std::runtime_error("GUI源码超过8MiB");
            }
            fs::create_directories((base / fs::u8path(name)).parent_path());
            std::ofstream output(base / fs::u8path(name), std::ios::binary);
            output << text;
            output.close();
            if (!output)
            {
                throw std::runtime_error("无法写入冻结GUI");
            }
        }
        for (const auto &[path, observation] : snapshot.dependencies)
        {
            if (!same_file_observation(observation, take(observe_file(Path {path.native()}))))
            {
                throw std::runtime_error("冻结依赖已变化");
            }
        }
    }
} // namespace StudioProject
