#include <libsimple/plugin/plugin_scope.hpp>
#include <cmath>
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
            .methods = {{"increment", number, ScriptResultSchema::value_result(number)},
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
            auto count = *call.arguments.as_signed_integer();
            if (call.method == "sample")
            {
                std::vector<ScriptValue> values;
                for (int i = 0; i < 32; ++i)
                {
                    double x = double(i) * 0.32 + double(count) * 0.24;
                    values.push_back(
                        ScriptValue::signed_integer(std::lround(58 + 38 * std::sin(x) + 14 * std::sin(2 * x))));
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
