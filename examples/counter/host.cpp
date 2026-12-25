#include <libsimple/runtime/runtime.hpp>
#include <libsimple/script/script.hpp>
#include <future>
#include <iostream>

using namespace Simple;
using namespace std::chrono_literals;

#define REQUIRE(expr)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            std::cerr << "failed line " << __LINE__ << ": " #expr "\n";                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    }                                                                                                                  \
    while (false)

int main(int argc, char **argv)
{
    REQUIRE(argc == 3);
    auto domain = ProcessPluginDomain::create({.search_roots = {Path {argv[1]}}});
    REQUIRE(domain);
    const str backend = argv[2];
    REQUIRE(
        (*domain)->ensure_script_backend({backend, backend == "lua" ? ".lua" : ".py", ScriptResourceLoadMode::Source}));
    auto host =
        Runtime::create({.worker_executor = {.worker_count = 1}, .create_main_dispatcher = false, .plugins = *domain});
    REQUIRE(host);
    auto target   = (*host)->worker_executor()->post_target();
    auto resolver = make_vfs_script_artifact_resolver();
    REQUIRE(resolver);
    auto runtime =
        ScriptRuntime::create({.plugins = *domain, .artifact_resolver = *resolver, .scheduler = (*host)->scheduler()});
    REQUIRE(runtime);
    auto context = (*runtime)->create_context({.name = "models", .backend = backend, .executor = target});
    REQUIRE(context);
    auto create = [&](str name)
    {
        return ScriptModel::create(
            {
                *context, target
        },
            {.name   = name,
             .module = {backend, name, backend == "lua" ? "counter.lua" : "counter.py", 1, Path::current()}});
    };
    auto a = create("first"), b = create("second");
    if (!a)
    {
        std::cerr << a.error().describe();
    }
    if (!b)
    {
        std::cerr << b.error().describe();
    }
    REQUIRE(a && b);
    REQUIRE((*a)->descriptor()->module_id == "first" && (*b)->descriptor()->module_id == "second");
    auto        observed = std::make_shared<std::promise<s64>>();
    auto        changed  = observed->get_future();
    const auto &fields   = (*a)->descriptor()->properties;
    auto        field    = std::ranges::find(fields, "count", &ScriptPropertyDescriptor::name);
    REQUIRE(field != fields.end());
    const auto index = static_cast<size_t>(field - fields.begin());
    auto       sub   = (*a)->subscribe(
        [observed, index](auto snapshot, auto indices)
        {
            if (std::ranges::find(indices, index) != indices.end() && snapshot->values[index].as_signed_integer() == 41)
            {
                observed->set_value(41);
            }
        });
    REQUIRE(sub);
    REQUIRE(!(*a)->set("count", ScriptValue::boolean(true)));
    REQUIRE(!(*a)->call("_set_count", {ScriptValue::signed_integer(12)}));
    auto written = (*a)->set("count", ScriptValue::signed_integer(41));
    if (!written)
    {
        std::cerr << written.error().describe();
    }
    REQUIRE(written);
    REQUIRE(changed.wait_for(3s) == std::future_status::ready && changed.get() == 41);
    REQUIRE((*a)->call("increment"));
    REQUIRE((*a)->run_until_idle(SteadyClock::now() + 2s));
    auto first = (*a)->get("count"), second = (*b)->get("count");
    REQUIRE(first && first->as_signed_integer() == 42 && second && second->as_signed_integer() == 0);
    std::cout << backend << ": first=42, second=0\n";
    (*a)->cancel();
    REQUIRE(!(*a)->call("increment"));
    REQUIRE((*b)->call("increment"));
    REQUIRE((*runtime)->shutdown(SteadyClock::now() + 5s));
    REQUIRE((*host)->shutdown({5s}));
    return 0;
}
