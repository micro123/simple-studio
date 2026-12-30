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

    CandidateReview::~CandidateReview()
    {
        if (scope)
        {
            scope->request_stop();
        }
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
        artifacts->content = base;
        artifacts->config  = config;
        artifacts->sources = before;
        std::vector<std::pair<str, str>> additional;
        for (const auto &change : changes)
        {
            additional.emplace_back(change.name, change.after);
        }
        freeze_preview(root, *artifacts, std::move(additional), stop);
        config = artifacts->config;
        before = artifacts->sources;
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
        artifacts->before = render_static_preview(executable, base, artifacts->directory / "before-view", page,
                                                  component, software, stop);
        artifacts->after = render_static_preview(executable, next, artifacts->directory / "after-view", page, component,
                                                 software, stop);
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
