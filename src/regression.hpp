#pragma once
#include <libsimple/native_gui/semantic_client.hpp>
#include <filesystem>

namespace StudioRegression
{
    using namespace Simple;
    using namespace Simple::NativeGui;

    struct Outcome
    {
        str                           message;
        std::optional<AutomationNode> failed;
    };

    Result<Outcome> replay(std::unique_ptr<SemanticClient> client, const str &application, const str &endpoint,
                           const std::filesystem::path &script, StopToken stop);
} // namespace StudioRegression
