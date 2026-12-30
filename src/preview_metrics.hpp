#pragma once
#include <libsimple/core/time/clock.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <deque>

namespace StudioCanvas
{
    // Private, same-build command accounting. RTT uses only the Studio clock.
    struct CommandAck
    {
        u64                 processed {}, bytes {}, batches {}, batch {}, max_batch {}, elapsed_us {};
        std::array<u64, 20> inputs {};
    };
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CommandAck, processed, bytes, batches, batch, max_batch, elapsed_us, inputs)

    struct CommandMetrics
    {
        struct Pending
        {
            u64                     seq {}, bytes {};
            Simple::SteadyTimePoint sent;
        };

        u64                 sent {}, written {}, pending_bytes {}, semantic_bytes {}, source_bytes {};
        CommandAck          acknowledged;
        std::deque<Pending> pending;
        std::deque<double>  samples;
        double              recent_ms {}, peak_ms {}, source_ms {};

        bool accepts(size_t bytes) const
        {
            return pending.size() < 4096 && bytes <= 8 * 1024 * 1024 - pending_bytes;
        }

        void published(size_t bytes, Simple::SteadyTimePoint now)
        {
            pending.push_back({++sent, bytes, now});
            written += bytes;
            pending_bytes += bytes;
        }

        double percentile(double fraction) const
        {
            if (samples.empty())
            {
                return 0;
            }
            std::vector<double> values(samples.begin(), samples.end());
            std::ranges::sort(values);
            return values[size_t((values.size() - 1) * fraction)];
        }

        double waiting_ms(Simple::SteadyTimePoint now) const
        {
            return pending.empty() ? 0 : std::chrono::duration<double, std::milli>(now - pending.front().sent).count();
        }

        void acknowledge(const nlohmann::json &message, Simple::SteadyTimePoint now)
        {
            for (auto name : {"processed", "bytes", "batches", "batch", "max_batch", "elapsed_us"})
            {
                if (!message.at(name).is_number_unsigned())
                {
                    throw std::runtime_error("命令确认字段无效");
                }
            }
            if (!message.at("inputs").is_array() || message.at("inputs").size() != acknowledged.inputs.size() ||
                !std::ranges::all_of(message.at("inputs"),
                                     [](const auto &v)
                                     {
                                         return v.is_number_unsigned();
                                     }))
            {
                throw std::runtime_error("命令输入计数无效");
            }
            const auto next = message.get<CommandAck>();
            if (next.processed < acknowledged.processed || next.processed > sent || next.bytes < acknowledged.bytes ||
                next.bytes > written || next.batches < acknowledged.batches || !next.batch || next.batch > 64 ||
                next.max_batch < next.batch || next.max_batch > 64 || next.max_batch < acknowledged.max_batch)
            {
                throw std::runtime_error("命令确认越界或倒退");
            }
            u64 total {};
            for (size_t i = 0; i < next.inputs.size(); ++i)
            {
                if (next.inputs[i] < acknowledged.inputs[i] || next.inputs[i] > next.processed - total)
                {
                    throw std::runtime_error("命令输入计数越界或倒退");
                }
                total += next.inputs[i];
            }
            if (next.processed == acknowledged.processed)
            {
                if (message != nlohmann::json(acknowledged))
                {
                    throw std::runtime_error("重复确认字段变化");
                }
                return;
            }
            u64 expected_bytes = acknowledged.bytes;
            for (const auto &item : pending)
            {
                if (item.seq > next.processed)
                {
                    break;
                }
                expected_bytes += item.bytes;
            }
            if (next.processed - acknowledged.processed != next.batch || next.batches != acknowledged.batches + 1 ||
                next.bytes != expected_bytes)
            {
                throw std::runtime_error("命令确认批次或字节不匹配");
            }
            recent_ms = 0;
            while (!pending.empty() && pending.front().seq <= next.processed)
            {
                const auto &item = pending.front();
                const auto  ms   = std::chrono::duration<double, std::milli>(now - item.sent).count();
                recent_ms        = std::max(recent_ms, ms);
                samples.push_back(ms);
                if (samples.size() > 512)
                {
                    samples.pop_front();
                }
                pending_bytes -= item.bytes;
                pending.pop_front();
            }
            peak_ms      = std::max(peak_ms, recent_ms);
            acknowledged = next;
        }
    };
} // namespace StudioCanvas
