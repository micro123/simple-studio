#pragma once
#include <libsimple/ipc/request_session.hpp>
#include <libsimple/ipc/listener.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <libsimple/core/os/process.hpp>
#include <filesystem>

namespace StudioProject::Assistant
{
    using namespace Simple;
    inline constexpr auto                    protocol = "studio.snapshot";
    inline constexpr size_t                  limit    = 8 * 1024 * 1024;
    inline constexpr IpcMessageChannelLimits limits {limit, limit, limit * 2, limit * 2};

    inline str application(const std::filesystem::path &root)
    {
        auto path = std::filesystem::canonical(root).generic_u8string();
        return "studio." + Crypto::hex_encode(*Crypto::sha256({reinterpret_cast<const u8 *>(path.data()), path.size()}))
                               .substr(0, 32);
    }
} // namespace StudioProject::Assistant
