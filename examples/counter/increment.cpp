#include <limits>
#include <libsimple/plugin/plugin_scope.hpp>
#include "samples.hpp"
#include <libsimple/script/native_factory.hpp>

namespace
{
    using namespace Simple;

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
                std::vector<ScriptValue> values;
                for (auto value : samples(count))
                {
                    values.push_back(ScriptValue::signed_integer(value));
                }
                done(ScriptInvocationResult::value_result(ScriptValue::array(std::move(values))));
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
        ScriptNativeFactoryDescriptor descriptor() const override
        {
            return contract();
        }

        Result<ScriptNativeCreateHandle> submit_create(ScriptNativeCreateRequest,
                                                       ScriptNativeCreateCompletion done) override
        {
            done(std::make_shared<Calculator>());
            return ScriptNativeCreateHandle {1};
        }
    };
} // namespace

bool simple_plugin_init(Simple::PluginScope &scope)
{
    return scope
        .register_extension<IScriptNativeFactory>({"libsimple.script.native", 1, get_type_id<IScriptNativeFactory>()},
                                                  "counter.math",
                                                  []
                                                  {
                                                      return Ref<IScriptNativeFactory> {new Factory};
                                                  })
        .has_value();
}
