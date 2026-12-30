#pragma once
#include "canvas_protocol.hpp"
#include "widgets.hpp"
#include <libsimple/ipc/listener.hpp>
#include <libsimple/native_gui/shared_canvas.hpp>
#include <libsimple/core/io/mapped_file.hpp>

namespace StudioCanvas
{
    // Same-build local canvas session; the existing control channel remains authoritative for edits.
    struct TextureServer
    {
        Simple::ProcessRuntimeDirectory directory;
        Simple::InterprocessLock        lock;
        Simple::IpcEndpointServer       server;
        Simple::IpcEndpointPublication  publication;
        Simple::IpcStream               stream;

        explicit TextureServer(const std::string &id)
            : directory(StudioUi::take(Simple::ProcessRuntimeDirectory::open({id}))),
              lock(StudioUi::take(Simple::InterprocessLock::acquire_until(
                  directory, "owner", Simple::SteadyClock::now() + std::chrono::seconds(1)))),
              server(StudioUi::take(Simple::IpcEndpointServer::create(
                  directory, lock,
                  {.application_id = id, .endpoint_name = "canvas", .protocol = "studio.gpu-canvas"}))),
              publication(StudioUi::take(Simple::IpcEndpointPublication::publish(directory, server.descriptor(), lock)))
        {}

        void send(const Simple::Gpu::SharedTexture &texture)
        {
            const auto deadline = Simple::SteadyClock::now() + std::chrono::seconds(3);
            if (!stream.open())
            {
                stream = StudioUi::take(server.next_session(deadline));
            }
            StudioUi::take(stream.write_handle(texture.memory, deadline));
            u8 accepted {};
            if (StudioUi::take(stream.read_some({&accepted, 1}, deadline)) != 1 || accepted != 1)
            {
                throw std::runtime_error("Studio 未确认共享 GPU 画布");
            }
        }
    };

    inline Simple::IpcStream connect_texture(const std::string &id, Simple::StopToken stop = {})
    {
        auto directory  = StudioUi::take(Simple::ProcessRuntimeDirectory::open({id, false}));
        auto descriptor = StudioUi::take(Simple::discover_ipc_endpoint(directory, "canvas"));
        return StudioUi::take(Simple::connect_ipc_endpoint(descriptor, directory,
                                                           Simple::SteadyClock::now() + std::chrono::seconds(2), stop));
    }
} // namespace StudioCanvas
