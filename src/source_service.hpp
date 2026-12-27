#pragma once
#include "widgets.hpp"
#include <libsimple/core/os/process.hpp>
#include <nlohmann/json.hpp>

namespace StudioUi
{
    using Json = nlohmann::json;

    inline Result<Json> query_service(SubProcessOptions options, const str &source, StopToken stop)
    {
        auto fail = [](str message)
        {
            return std::unexpected(Error {ErrorKind::InvalidState, "studio.language", 0, std::move(message)});
        };
        options.stdin_mode = options.stdout_mode = SubProcessStreamMode::Pipe;
        options.stderr_mode                      = SubProcessStreamMode::Null;
        SubProcess child;
        if (auto result = child.start(std::move(options)); !result)
        {
            return fail(result.error().message);
        }
        auto                deadline = SteadyClock::now() + std::chrono::seconds(10);
        std::span<const u8> input(reinterpret_cast<const u8 *>(source.data()), source.size());
        while (!input.empty())
        {
            auto sent = child.write_stdin(input, deadline);
            if (!sent)
            {
                return fail(sent.error().message);
            }
            input = input.subspan(*sent);
        }
        child.close_stdin();
        str                  output;
        std::array<u8, 8192> buffer;
        while (!stop.stop_requested() && SteadyClock::now() < deadline)
        {
            auto count = child.read_stdout(buffer, SteadyClock::now() + std::chrono::milliseconds(100));
            if (!count)
            {
                if (count.error().kind == ErrorKind::TimedOut)
                {
                    continue;
                }
                return fail(count.error().message);
            }
            if (!*count)
            {
                auto result = Json::parse(output, nullptr, false);
                if (!result.is_object())
                {
                    return fail("Language service unavailable");
                }
                if (result.contains("error"))
                {
                    return fail(result["error"].get<str>());
                }
                return result;
            }
            output.append(reinterpret_cast<const char *>(buffer.data()), *count);
        }
        return fail("Language service timed out");
    }

} // namespace StudioUi
