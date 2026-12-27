#include <limits>
#include <numeric>
#include <mutex>
#include <libsimple/visualization/charts.hpp>
#include <libsimple/plugin/plugin_scope.hpp>
#include "samples.hpp"
#include <libsimple/script/native_factory.hpp>

namespace
{
    using namespace Simple;

    struct SignalBuffer
    {
        std::mutex    mutex;
        Charts::Model chart {.series = {{.id = 1, .name = "Signal", .points = {{0, 0}, {1, 0}}}}};
    };

    ScriptNativeFactoryDescriptor contract()
    {
        const auto number = ScriptValueSchema::exact(ScriptValueKind::SignedInteger);
        return {
            .kind             = "counter.math",
            .create_arguments = ScriptValueSchema::any(),
            .methods = {{"balance", ScriptValueSchema::array_of(number), ScriptResultSchema::value_result(number)},
                        {"increment", number, ScriptResultSchema::value_result(number)},
                        {"sample", number, ScriptResultSchema::value_result(ScriptValueSchema::array_of(number))}}
        };
    }

    class Calculator final: public IScriptNativeObject
    {
    public:
        explicit Calculator(std::shared_ptr<SignalBuffer> owner): buffer(std::move(owner)) {}

        std::shared_ptr<SignalBuffer> buffer;
        ScriptNativeFactoryDescriptor descriptor() const override
        {
            return contract();
        }

        Result<ScriptNativeRequestHandle> submit(ScriptNativeCall call, ScriptNativeCompletion done) override
        {
            if (call.method == "balance")
            {
                s64 total = 0;
                for (const auto &entry : *call.arguments.as_array())
                {
                    const auto amount = *entry.as_signed_integer();
                    if ((amount > 0 && total > std::numeric_limits<s64>::max() - amount) ||
                        (amount < 0 && total < std::numeric_limits<s64>::min() - amount))
                    {
                        return std::unexpected(
                            Error {ErrorKind::InvalidArgument, "counter.math", 0, "Balance overflow"});
                    }
                    total += amount;
                }
                done(ScriptInvocationResult::value_result(ScriptValue::signed_integer(total)));
                return ScriptNativeRequestHandle {1};
            }
            auto count = *call.arguments.as_signed_integer();
            if (call.method == "sample")
            {
                auto                       input = samples(count);
                std::vector<Charts::Point> points;
                points.reserve(input.size());
                s64 total = 0, peak = std::numeric_limits<s64>::min();
                for (size_t i = 0; i < input.size(); ++i)
                {
                    auto value = std::midpoint(input[i], input[i ? i - 1 : 0]);
                    points.push_back({double(i), double(value)});
                    total += value;
                    peak = std::max<s64>(peak, value);
                }
                {
                    std::lock_guard lock(buffer->mutex);
                    buffer->chart.series.front().points = std::move(points);
                }
                done(ScriptInvocationResult::value_result(
                    ScriptValue::array({ScriptValue::signed_integer(peak), ScriptValue::signed_integer(total),
                                        ScriptValue::signed_integer(input.size())})));
                return ScriptNativeRequestHandle {1};
            }
            if (count == std::numeric_limits<s64>::max())
            {
                return std::unexpected(Error {ErrorKind::InvalidArgument, "counter.math", 0, "Counter overflow"});
            }
            done(ScriptInvocationResult::value_result(ScriptValue::signed_integer(count + 1)));
            return ScriptNativeRequestHandle {1};
        }

        Result<ScriptNativeRequestHandle> submit_export(ScriptNativeExportRequest,
                                                        ScriptNativeExportCompletion) override
        {
            return std::unexpected(Error {ErrorKind::Unsupported, "counter.math", 0, "No exports"});
        }

        void request_stop() noexcept override {}

        Result<ScriptNativeRequestHandle> submit_close(ScriptNativeCloseRequest,
                                                       ScriptNativeCloseCompletion done) override
        {
            done({});
            return ScriptNativeRequestHandle {1};
        }
    };

    class Factory final: public IScriptNativeFactory
    {
    public:
        explicit Factory(std::shared_ptr<SignalBuffer> owner): buffer(std::move(owner)) {}

        std::shared_ptr<SignalBuffer> buffer;
        ScriptNativeFactoryDescriptor descriptor() const override
        {
            return contract();
        }

        Result<ScriptNativeCreateHandle> submit_create(ScriptNativeCreateRequest,
                                                       ScriptNativeCreateCompletion done) override
        {
            done(std::make_shared<Calculator>(buffer));
            return ScriptNativeCreateHandle {1};
        }
    };
} // namespace

bool simple_plugin_init(Simple::PluginScope &scope)
{
    using namespace Simple;
    auto buffer     = std::make_shared<SignalBuffer>();
    auto registered = scope.register_extension<Charts::Model>(
        {"libsimple.chart.model", 1, get_type_id<Charts::Model>()}, "counter.signal",
        [buffer]()
        {
            std::lock_guard lock(buffer->mutex);
            return Ref<Charts::Model> {new Charts::Model(buffer->chart)};
        });
    if (!registered)
    {
        return false;
    }
    return scope
        .register_extension<IScriptNativeFactory>({"libsimple.script.native", 1, get_type_id<IScriptNativeFactory>()},
                                                  "counter.math",
                                                  [buffer]
                                                  {
                                                      return Ref<IScriptNativeFactory> {new Factory(buffer)};
                                                  })
        .has_value();
}
