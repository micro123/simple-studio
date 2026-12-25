#pragma once
#include "frame.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace StudioLayout
{
    inline bool export_frames(const str &path, const FrameTraceSnapshot &s, const InputTraceSnapshot *input)
    {
        using Json = nlohmann::json;
        auto ns    = [](Duration d)
        {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
        };
        auto hotspot = [&](const FrameHotspot &h)
        {
            return Json {
                {"node",    h.node    },
                {"calls",   h.calls   },
                {"peak_ns", ns(h.peak)}
            };
        };
        auto resources = [](const FrameResources &r)
        {
            return Json {
                {"atlas_uploads", r.atlas_uploads },
                {"atlas_retired", r.retired_pages },
                {"atlas_live",    r.atlas_textures},
                {"image_uploads", r.image_uploads },
                {"image_retired", r.retired_images},
                {"image_live",    r.image_textures},
                {"image_bytes",   r.image_bytes   }
            };
        };
        Json report = {
            {"window",     static_cast<u64>(s.window)                                      },
            {"scene",      s.scene                                                         },
            {"session",    s.session                                                       },
            {"elapsed_ns", ns(s.elapsed)                                                   },
            {"dropped",    s.dropped                                                       },
            {"backend",    s.renderer == RenderApi::Software ? "software"
                        : s.renderer == RenderApi::Vulkan ? "vulkan"
                                                          : "opengl"},
            {"initial",    resources(s.initial)                                            },
            {"gpu_ns",     nullptr                                                         },
            {"frames",     Json::array()                                                   },
            {"inputs",     nullptr                                                         }
        };
        if (input && input->window == s.window && input->scene == s.scene)
        {
            report["inputs"]         = Json::array();
            report["inputs_dropped"] = input->dropped;
            for (auto &i : input->records)
            {
                report["inputs"].push_back({
                    {"before_submission", i.frame + 1       },
                    {"kind",              input_kind(i.kind)},
                    {"receiver",          i.receiver        },
                    {"target",            i.target          },
                    {"duration_ns",       ns(i.duration)    }
                });
            }
        }
        for (auto &f : s.frames)
        {
            auto &t   = f.timings;
            auto &v   = f.invalidations;
            Json  row = {
                {"submission",    f.submitted           },
                {"host_ns",       ns(f.duration)        },
                {"layout_passes", f.layouts             },
                {"layout_ns",     ns(t.layout)          },
                {"record_ns",     ns(t.record)          },
                {"setup_ns",      ns(t.setup)           },
                {"render_ns",     ns(t.render)          },
                {"present_ns",    ns(t.swap)            },
                {"accept_ns",     ns(t.accept)          },
                {"requests",      v.count               },
                {"untracked",     v.untracked           },
                {"measure",       hotspot(v.measure)    },
                {"arrange",       hotspot(v.arrange)    },
                {"draw",          hotspot(v.draw)       },
                {"binding",       hotspot(v.binding)    },
                {"resources",     resources(f.resources)},
                {"damage_px",     nullptr               }
            };
            if (auto &r = f.damage; r)
            {
                row["damage_px"] = {r->x, r->y, r->width, r->height};
            }
            report["frames"].push_back(std::move(row));
        }
        std::ofstream file(path, std::ios::app);
        return bool(file << report.dump() << std::endl);
    }
} // namespace StudioLayout
