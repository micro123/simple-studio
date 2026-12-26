#include "workbench.hpp"
#include "source.hpp"
#include <libsimple/ipc/endpoint.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <libsimple/core/encoding/utf8.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <libsimple/core/utils/uuid.hpp>
#include <map>
#include <thread>

namespace StudioProject
{
    namespace fs = std::filesystem;
    using namespace StudioUi;
    using namespace std::chrono_literals;

    Workbench::Run::~Run()
    {
        timer.cancel();
        completion.disconnect();
        if (scope)
        {
            scope->request_stop();
        }
    }

    Result<str> run_tool(SubProcessOptions options, const str &target, StopToken stop)
    {
        auto fail = [](str error)
        {
            return std::unexpected(Error {ErrorKind::InvalidState, "studio.tool", 0, std::move(error)});
        };
        options.stdin_mode  = SubProcessStreamMode::Null;
        options.stdout_mode = options.stderr_mode = SubProcessStreamMode::Pipe;
        SubProcess builder;
        if (auto launched = builder.start(std::move(options)); !launched)
        {
            return fail("构建启动失败    " + launched.error().message);
        }
        str        output, errors;
        const auto deadline = SteadyClock::now() + 5min;
        for (;;)
        {
            if (stop.stop_requested())
            {
                return fail("已停止构建");
            }
            if (SteadyClock::now() >= deadline)
            {
                return fail("构建超时");
            }
            auto exit = builder.poll();
            if (!exit)
            {
                return fail(exit.error().message);
            }
            bool                 received = false;
            std::array<u8, 8192> buffer;
            for (bool error : {false, true})
            {
                auto bytes = error ? builder.read_stderr(buffer, SteadyClock::now())
                                   : builder.read_stdout(buffer, SteadyClock::now());
                if (!bytes)
                {
                    if (bytes.error().kind != ErrorKind::TimedOut)
                    {
                        return fail(bytes.error().message);
                    }
                    continue;
                }
                if (!*bytes)
                {
                    continue;
                }
                received   = true;
                auto &text = error ? errors : output;
                text.append(reinterpret_cast<const char *>(buffer.data()), *bytes);
                if (text.size() > 8192)
                {
                    text.erase(0, text.size() - 8192);
                }
            }
            if (received)
            {
                continue;
            }
            if (*exit)
            {
                if (!(*exit)->succeeded())
                {
                    auto &why = errors.empty() ? output : errors;
                    if (!is_valid_utf8(why))
                    {
                        why.clear();
                    }
                    for (char &ch : why)
                    {
                        if (ch == '\n' || ch == '\r' || ch == '\0')
                        {
                            ch = ' ';
                        }
                    }
                    return fail(std::format("构建失败    {}    退出码 {}    {}", target, (*exit)->exit_code, why));
                }
                return output;
            }
            std::this_thread::sleep_for(15ms);
        }
    }

    Result<Workbench::Launch> Workbench::launch(fs::path profile, fs::path directory, fs::path page, bool regression,
                                                std::atomic<RunPhase> &phase, StopToken stop)
    try
    {
        auto fail = [](str error)
        {
            return std::unexpected(Error {ErrorKind::InvalidState, "studio.run", 0, std::move(error)});
        };
        using Json = nlohmann::json;
        if (fs::file_size(profile) > 64 * 1024)
        {
            return fail("候选配置过大");
        }
        auto       config        = Json::parse(std::ifstream(profile));
        auto       target        = config.at("target").get<str>();
        auto       build         = config.at("build").get<fs::path>();
        auto       cmake         = config.at("cmake").get<fs::path>();
        auto       binary        = config.at("executable").get<fs::path>();
        auto       sdk           = config.at("sdk").get<fs::path>();
        auto       configuration = config.at("config").get<str>();
        auto       args          = config.at("args").get<std::vector<str>>();
        auto       test          = regression ? config.at("test").get<fs::path>() : fs::path {};
        const auto environment   = config.value("environment", std::map<str, str> {});
        Launch     result;
        result.application = config.at("application").get<str>();
        result.endpoint    = config.at("endpoint").get<str>();
        if (target.empty() || target.front() == '-' || !build.is_absolute() || !cmake.is_absolute() ||
            (regression && !test.is_absolute()) || !binary.is_absolute() || !sdk.is_absolute() ||
            !fs::is_regular_file(build / "CMakeCache.txt") || result.application.empty() || result.endpoint.empty())
        {
            return fail("请指定已配置的 CMake 候选");
        }
        auto runtime = ProcessRuntimeDirectory::open({result.application, false});
        if (runtime && discover_ipc_endpoint(*runtime, result.endpoint))
        {
            return fail("端点属于其他进程，请先关闭已运行的实例");
        }
        SubProcessOptions options;
        options.executable = Path {cmake.native()};
        options.arguments  = {"--build", Path {build.native()}.path(), "--target", target};
        if (!configuration.empty())
        {
            options.arguments.insert(options.arguments.end(), {"--config", configuration});
        }
        if (auto built = run_tool(std::move(options), target, stop); !built)
        {
            return std::unexpected(built.error());
        }
        if (config != Json::parse(std::ifstream(profile)))
        {
            return fail("构建期间候选配置已变化，请重新运行");
        }
        phase           = RunPhase::Start;
        auto entry_path = Path {(directory / page).native()};
        auto document   = take(UiDocument::load(entry_path));
        auto frozen     = take(document.freeze_imports(
            [&](const Path &file)
            {
                return StudioSource::resolve(directory, file).has_value();
            }));
        auto resources  = frozen.dependency_digest();
        if (resources.empty())
        {
            resources = document.source_snapshot()->digest;
        }
        auto digest = [](const fs::path &path)
        {
            return Crypto::hex_encode(take(Crypto::sha256_file(Path {path.native()}))).substr(0, 12);
        };
        result.versions =
            std::format("{}  {}  {}    应用 {}    SDK {}    资源 {}", target, configuration,
                        config.at("version").get<str>(), digest(binary), digest(sdk), resources.substr(0, 12));
        if (stop.stop_requested())
        {
            return fail("已取消启动");
        }
        for (auto &arg : args)
        {
            if (arg == "{entry}")
            {
                arg = entry_path.path();
            }
        }
        options                   = {};
        options.executable        = Path {binary.native()};
        options.arguments         = std::move(args);
        options.working_directory = Path {directory.native()};
        options.environment.assign(environment.begin(), environment.end());
        options.hide_window = false;
        options.stdin_mode  = SubProcessStreamMode::Null;
        result.process      = std::make_unique<SubProcess>();
        auto &child         = *result.process;
        take(child.start(std::move(options)));
        const auto pid     = child.id();
        auto       expires = SteadyClock::now() + 10s;
        while (!stop.stop_requested())
        {
            if (auto exited = take(child.poll()))
            {
                return fail(std::format("目标启动后退出    退出码 {}", exited->exit_code));
            }
            if (SteadyClock::now() >= expires)
            {
                return fail("调试端点启动超时");
            }
            if (!runtime)
            {
                runtime = ProcessRuntimeDirectory::open({result.application, false});
            }
            if (runtime)
            {
                auto descriptor = discover_ipc_endpoint(*runtime, result.endpoint);
                if (descriptor)
                {
                    if (descriptor->owner.pid != pid)
                    {
                        return fail("端点属于其他进程，已停止本次候选");
                    }
                    auto bound = [&]
                    {
                        auto current = discover_ipc_endpoint(*runtime, result.endpoint);
                        return current && current->owner == descriptor->owner &&
                               current->endpoint_id == descriptor->endpoint_id && !take(child.poll()) &&
                               !stop.stop_requested();
                    };
                    if (regression)
                    {
                        phase         = RunPhase::Replay;
                        auto semantic = take(SemanticClient::connect(result.application, result.endpoint,
                                                                     SteadyClock::now() + 3s, stop));
                        if (!bound())
                        {
                            return fail("回归连接的目标已变化");
                        }
                        auto outcome = StudioRegression::replay(std::move(semantic), result.application,
                                                                result.endpoint, test, stop);
                        if (!outcome)
                        {
                            return fail(outcome.error().message);
                        }
                        result.outcome = std::move(*outcome);
                        result.outcome.message += "    " + Path {test.native()}.filename();
                    }
                    phase         = RunPhase::Inspect;
                    result.client = take(
                        InspectionClient::connect(result.application, result.endpoint, SteadyClock::now() + 3s, stop));
                    if (!bound())
                    {
                        return fail("检查连接的目标已变化");
                    }
                    auto windows = take(result.client->targets(SteadyClock::now() + 3s, stop));
                    if (windows.empty())
                    {
                        return fail("调试目标没有窗口");
                    }
                    if (!regression)
                    {
                        result.outcome.message = "调试已连接";
                    }
                    return result;
                }
            }
            std::this_thread::sleep_for(65ms);
        }
        return fail("已停止");
    }
    catch (const std::exception &error)
    {
        str message = error.what();
        return std::unexpected(
            Error {ErrorKind::InvalidState, "studio.run", 0,
                   is_valid_utf8(message) ? "运行失败    " + message : "运行失败，请检查候选文件和构建目录"});
    }

    void Workbench::select_sample(size_t index)
    {
        auto &run    = *run_session;
        run.selected = index;
        auto &sample = run.samples.at(index);
        take(run.preset->set_text(std::format("{}/{}    {}", index + 1, run.samples.size(), sample.description)));
        take(run.thumbnail->set_source(sample.image));
        report = true;
    }

    void Workbench::compare_visual()
    {
        if (tool_job.task)
        {
            note("请等待当前工具完成");
            return;
        }
        auto &run = *run_session;
        take(run.results->set_visibility(Visibility::Visible));
        take(run.visual->set_text("视觉    正在比较磁盘页面"));
        take(run.preset->set_text(""));
        take(run.thumbnail->set_source(""));
        run.samples.clear();
        for (auto *b : {run.previous, run.next, run.compare})
        {
            take(b->set_enabled(false));
        }
        auto samples = std::make_shared<std::vector<Run::Sample>>();
        start_tool(
            "视觉回归",
            [profile = run.profile, samples](StopToken stop) -> Result<str>
            {
                using Json = nlohmann::json;
                try
                {
                    if (fs::file_size(profile) > 64 * 1024)
                    {
                        throw std::runtime_error("候选配置过大");
                    }
                    auto config = Json::parse(std::ifstream(profile));
                    if (!config.contains("visual"))
                    {
                        throw std::runtime_error("候选未指定 visual.plan 和 visual.baseline");
                    }
                    const auto &visual = config.at("visual");
                    auto        plan   = profile.parent_path() / visual.at("plan").get<fs::path>();
                    auto        base   = profile.parent_path() / visual.at("baseline").get<fs::path>();
                    auto        output = config.at("build").get<fs::path>() / ("studio-visual-" + Guid {}.to_string());
                    SubProcessOptions options;
                    options.executable = take(current_module_path());
                    options.arguments  = {"--preview",
                                          Path {plan.native()}.path(),
                                          "--snapshot-only",
                                          "--baseline",
                                          Path {base.native()}.path(),
                                          "--snapshot",
                                          Path {output.native()}.path()};
                    auto result        = run_tool(std::move(options), "视觉回归", stop);
                    if (!result)
                    {
                        return std::unexpected(result.error());
                    }
                    auto   manifest = Json::parse(std::ifstream(output / "report.json"));
                    size_t same {}, changed {}, review {};
                    for (const auto &row : manifest.at("samples"))
                    {
                        str verdict;
                        if (row.at("comparison") == "review")
                        {
                            ++review;
                            verdict = row.at("timeout").get<bool>() ? "就绪超时" : "条件不一致或证据不足";
                        }
                        else
                        {
                            bool equal = row.at("comparison") == "same";
                            if (equal)
                            {
                                ++same;
                            }
                            else
                            {
                                ++changed;
                            }
                            verdict = std::format("{}    {} px", equal ? "一致" : "差异",
                                                  row.at("changed_pixels").get<size_t>());
                            if (row.at("structure_changed").get<bool>())
                            {
                                verdict += "    结构变化";
                            }
                            if (row.at("checks_changed").get<bool>())
                            {
                                verdict += "    检查点变化";
                            }
                        }
                        bool diff  = row.contains("diff");
                        auto image = output / row.at(diff ? "diff" : "image").get<fs::path>();
                        samples->push_back({row.at("preset").get<str>() + "    " + verdict +
                                                (diff ? "    ·    差异图" : "    ·    当前帧"),
                                            Path {image.native()}.path()});
                    }
                    return std::format("视觉    {} / {}    一致 {}    差异 {}    待复核 {}    {}",
                                       Path {plan.native()}.filename(), Path {base.native()}.filename(), same, changed,
                                       review, Path {output.native()}.filename());
                }
                catch (const std::exception &e)
                {
                    return std::unexpected(Error {ErrorKind::InvalidArgument, "studio.visual", 0, e.what()});
                }
            },
            [this, samples](Result<str> result)
            {
                auto &run = *run_session;
                take(run.compare->set_enabled(true));
                if (result)
                {
                    run.samples = std::move(*samples);
                    take(run.next->set_enabled(true));
                    take(run.previous->set_enabled(true));
                    select_sample(0);
                }
                take(run.visual->set_text(result ? *result : "视觉    " + result.error().message));
                note(result ? "视觉比较已完成" : "视觉比较失败");
            });
    }

    void Workbench::run_note(str text)
    {
        auto &run = *run_session;
        take(run.status->set_text(std::move(text)));
        bool active = run.process || run.task;
        take(run.build->set_enabled(!active));
        take(run.test->set_enabled(!active));
        take(run.rerun->set_enabled(!active));
        take(run.stop->set_enabled(active && !run.cancelling));
        report = true;
        window.request_redraw();
    }

    void Workbench::start_run(bool regression)
    {
        auto &run = *run_session;
        if (closing || exiting)
        {
            return;
        }
        if (run.task || run.process)
        {
            note("请先停止当前候选");
            return;
        }
        if (regression)
        {
            take(run.semantic->set_text("语义    正在构建"));
            take(run.identity->set_text("构建    等待本次结果"));
        }
        take(run.versions->set_text(""));
        take(run.versions->set_visibility(Visibility::Collapsed));
        take(runtime->set_visibility(Visibility::Collapsed));
        take(runtime->set_text(""));
        run.phase     = std::make_shared<std::atomic<RunPhase>>(RunPhase::Build);
        run.displayed = RunPhase::Build;
        auto job      = run.scope->submit(
            [profile = run.profile, directory = root, page = entry, regression, phase = run.phase](TaskContext &ctx)
            {
                return launch(profile, directory, page, regression, *phase, ctx.stop.stop_token());
            });
        if (!job)
        {
            if (regression)
            {
                take(run.semantic->set_text("语义    " + job.error().message));
            }
            run_note(job.error().message);
            return;
        }
        run.task = std::move(*job);
        run_note(regression ? "正在构建回归候选    使用磁盘源码" : "正在构建调试候选    使用磁盘源码");
        run.completion = take(run.task->connect_completion(
            app.runtime().main_executor()->post_target(),
            {.run =
                 [this, regression]
             {
                 auto &run    = *run_session;
                 auto  result = run.task->take_result();
                 run.task.reset();
                 run.completion.disconnect();
                 if (regression)
                 {
                     take(run.semantic->set_text("语义    " + (run.cancelling ? str("已停止")
                                                               : result       ? result->outcome.message
                                                                              : result.error().message)));
                     take(run.identity->set_text(result && !run.cancelling ? result->versions
                                                                           : "构建    无已核对的回归结果"));
                 }
                 if (std::exchange(run.cancelling, false))
                 {
                     run_note("任务已停止");
                     return;
                 }
                 if (!result)
                 {
                     run_note(result.error().message);
                     return;
                 }
                 run.process = std::move(result->process);
                 // Reserve the location row before selection scrolls to the bottom of the editor.
                 take(runtime->set_text("在检查器中选择控件，按 F4 定位项目源码"));
                 take(runtime->set_visibility(Visibility::Visible));
                 take(run.versions->set_text(result->versions));
                 take(run.versions->set_visibility(Visibility::Visible));
                 run_note(result->outcome.message + "    PID " + std::to_string(run.process->id()));
                 inspect_run(result->application, result->endpoint, std::move(result->client), result->outcome.failed);
             },
             .reject = [](Error) {}}));
    }

    void Workbench::stop_run()
    {
        auto &run = *run_session;
        if (run.task)
        {
            run.cancelling = true;
            run.task->request_cancel();
            run_note("正在停止…");
        }
        else if (run.process)
        {
            pending.push_back(
                [this]
                {
                    close_inspector();
                    if (!workspace->snapshot()->hidden.contains("inspector"))
                    {
                        take(workspace->hide("main", {"inspector"}));
                    }
                    if (active)
                    {
                        open(*active, {}, true);
                    }
                });
            run.process.reset();
            take(runtime->set_visibility(Visibility::Collapsed));
            take(runtime->set_text(""));
            take(run.versions->set_visibility(Visibility::Collapsed));
            take(run.versions->set_text(""));
            run_note("候选已停止");
        }
    }

    void Workbench::poll_run()
    {
        auto &run = *run_session;
        if (run.task && !run.cancelling && run.displayed != *run.phase)
        {
            run.displayed = run.phase->load();
            run_note(run.displayed == RunPhase::Start    ? "构建成功，正在核对版本与端点"
                     : run.displayed == RunPhase::Replay ? "正在执行回归步骤"
                                                         : "正在连接检查器");
        }
        if (run.process)
        {
            auto exited = run.process->poll();
            if (!exited || *exited)
            {
                stop_run();
                run_note(exited ? std::format("候选已退出    退出码 {}", (*exited)->exit_code)
                                : exited.error().message);
            }
        }
    }
} // namespace StudioProject
