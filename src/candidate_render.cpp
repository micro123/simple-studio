#include "candidate_review.hpp"
#include "profile.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/core/io/versioned_paged_file_reader.hpp>
#include <libsimple/core/os/process.hpp>
#include <libsimple/platform/system_font.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <fstream>
#include <thread>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;
    using Json   = nlohmann::json;
    using namespace std::chrono_literals;

    ReviewArtifacts::~ReviewArtifacts()
    {
        std::error_code ec;
        fs::remove_all(directory, ec);
    }

    CandidateReview::~CandidateReview()
    {
        if (scope)
        {
            scope->request_stop();
        }
    }

    static void copy_review_file(const fs::path &input, const fs::path &output, ReviewArtifacts &artifacts,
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

    static Json render_review_side(const fs::path &executable, const fs::path &snapshot, const fs::path &output,
                                   const str &page, const str &component, bool software, StopToken stop)
    {
        SubProcessOptions options;
        options.executable = Path {executable.native()};
        options.arguments  = {"--snapshot", snapshot.string(), "--project", snapshot.string(), "--entry",
                              page,         "--component",     component,   "--review-export", output.string()};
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
        std::ifstream stream(output / "view.json");
        Json          result;
        if (!stream || !(stream >> result) || !fs::is_regular_file(output / "canvas.png"))
        {
            throw std::runtime_error("候选渲染产物不完整");
        }
        return result;
    }

    Result<std::shared_ptr<ReviewArtifacts>> render_candidate(fs::path root, fs::path executable, fs::path directory,
                                                              str page, str component, Json config,
                                                              std::map<str, str>                   before,
                                                              std::vector<CandidateReview::Change> changes,
                                                              bool software, StopToken stop)
    try
    {
        auto artifacts       = std::make_shared<ReviewArtifacts>();
        artifacts->directory = std::move(directory);
        const auto base = artifacts->directory / "before", next = artifacts->directory / "after";
        fs::create_directories(base);
        fs::create_directories(next);
        size_t bytes = 0;
        // Profile resources are frozen once, then both sides consume the exact same bytes.
        for (fs::recursive_directory_iterator it(root), end; it != end; ++it)
        {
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
            copy_review_file(it->path(), base / relative, *artifacts, bytes, stop);
        }
        for (const auto &change : changes)
        {
            if (change.disk_absent)
            {
                if (fs::exists(root / fs::u8path(change.name)))
                {
                    throw std::runtime_error("新建文件已出现：" + change.name);
                }
                artifacts->disk[change.name] = nullptr;
            }
            else
            {
                const auto read = take(read_ui_source_file(Path {(root / fs::u8path(change.name)).native()}));
                if (read.text != change.disk_before)
                {
                    throw std::runtime_error("冻结期间磁盘已变化：" + change.name);
                }
                artifacts->disk[change.name] = read.text;
                artifacts->dependencies.emplace(root / fs::u8path(change.name), read.observation);
            }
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
                    copy_review_file(fs::path(source.path()), base / relative, *artifacts, bytes, stop);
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
                copy_review_file(fs::path(source.path()), base / relative, *artifacts, bytes, stop);
            }
        }
        // Resolve the union of both import graphs, including existing components not yet indexed by Studio.
        std::map<str, str> graph = before;
        for (const auto &change : changes)
        {
            graph[change.name] = change.after;
        }
        std::vector<std::pair<str, str>> pending;
        for (const auto &[name, text] : before)
        {
            pending.emplace_back(name, text);
        }
        for (const auto &change : changes)
        {
            pending.emplace_back(change.name, change.after);
        }
        std::set<str> loaded;
        for (const auto &[name, text] : graph)
        {
            loaded.insert(name);
        }
        for (size_t cursor = 0; cursor < pending.size(); ++cursor)
        {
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
                artifacts->dependencies.emplace(fs::path(path.path()), read.observation);
                before[key]                      = read.text;
                artifacts->gui_dependencies[key] = read.text;
                pending.emplace_back(key, read.text);
            }
        }
        const auto family = config.value("font_family", Simple::NativeDesigner::PreviewSettingsInput {}.font_family);
        if (!config.contains("font_file"))
        {
            const auto font = take(resolve_system_font(family, U"0Aa"));
            copy_review_file(fs::path(font.path.path()), base / ".review-font.ttf", *artifacts, bytes, stop);
            config["font_file"]  = ".review-font.ttf";
            config["face_index"] = font.face_index;
        }
        // Copy immutable resources before overlaying the two independent GUI graphs.
        fs::copy(base, next, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        auto write = [](const fs::path &file, const str &text)
        {
            fs::create_directories(file.parent_path());
            std::ofstream output(file, std::ios::binary);
            output << text;
            output.close();
            if (!output)
            {
                throw std::runtime_error("无法写入审阅快照");
            }
        };
        for (const auto &[name, text] : before)
        {
            write(base / fs::u8path(name), text);
            write(next / fs::u8path(name), text);
        }
        for (const auto &change : changes)
        {
            write(next / fs::u8path(change.name), change.after);
        }
        auto profile = fs::u8path(page);
        profile.replace_extension(".preview.json");
        write(base / profile, config.dump());
        write(next / profile, config.dump());
        artifacts->before =
            render_review_side(executable, base, artifacts->directory / "before-view", page, component, software, stop);
        artifacts->after =
            render_review_side(executable, next, artifacts->directory / "after-view", page, component, software, stop);
        for (const auto &[path, observation] : artifacts->dependencies)
        {
            if (!same_file_observation(observation, take(observe_file(Path {path.native()}))))
            {
                throw std::runtime_error("审阅资源已变化，请重新审阅");
            }
        }
        return artifacts;
    }
    catch (const std::exception &error)
    {
        return std::unexpected(Error {ErrorKind::InvalidState, "studio.review", 0, error.what()});
    }
} // namespace StudioProject
