#pragma once
#include <libsimple/core/io/mapped_file.hpp>
#include <libsimple/native_gui/diagnostics.hpp>
#include <libsimple/native_gui/source_inspector.hpp>
#include <libsimple/native_gui/external_view.hpp>
#include <libsimple/gpu/shared_texture.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>

// Private, same-build Studio/worker messages. No project factories or input injection live here.
namespace nlohmann
{
    template <class T>
    struct adl_serializer<std::optional<T>>
    {
        static void to_json(json &j, const std::optional<T> &v)
        {
            if (v)
            {
                j = *v;
            }
            else
            {
                j = nullptr;
            }
        }

        static void from_json(const json &j, std::optional<T> &v)
        {
            if (j.is_null())
            {
                v.reset();
            }
            else
            {
                v = j.get<T>();
            }
        }
    };
} // namespace nlohmann

namespace Simple::NativeGui
{
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Point, x, y)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Rect, x, y, width, height)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Thickness, left, top, right, bottom)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Layout, width, height, min_width, min_height, padding, gap, flex, margin,
                                       max_width, max_height, horizontal_alignment, vertical_alignment, row, column,
                                       row_span, column_span, x, y, dock)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(GridTrack, unit, value, minimum, maximum)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Style, foreground, background, border, accent, font_size, border_width, cursor,
                                       font_family, font_weight, font_style)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(UiSourceLocation, file, line, column)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(DiagnosticOrigin, source, type, name, component, page_instance, source_identity,
                                       dependency_generation, source_begin, source_end, source_digest,
                                       dependency_digest)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(StyleOrigin, layer, index, provider, source)

    inline void to_json(nlohmann::json &j, const StyleContribution &v)
    {
        j = {
            {"property", v.property     },
            {"type",     v.value.index()},
            {"origin",   v.origin       },
            {"winner",   v.winner       }
        };
        std::visit(
            [&](const auto &value)
            {
                j["value"] = value;
            },
            v.value);
    }

    inline void from_json(const nlohmann::json &j, StyleContribution &v)
    {
        j.at("property").get_to(v.property);
        j.at("origin").get_to(v.origin);
        j.at("winner").get_to(v.winner);
        const auto &value = j.at("value");
        switch (j.at("type").get<unsigned>())
        {
        case 0:
            v.value = value.get<Color>();
            break;
        case 1:
            v.value = value.get<float>();
            break;
        case 2:
            v.value = value.get<Simple::Platform::CursorKind>();
            break;
        case 3:
            v.value = value.get<std::string>();
            break;
        case 4:
            v.value = value.get<int>();
            break;
        case 5:
            v.value = value.get<Simple::Platform::Text::FontStyle>();
            break;
        default:
            throw std::runtime_error("画布样式值无效");
        }
    }
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(BindingStatistics, active, dirty, evaluating, evaluations)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(BindingDiagnostic, property, source, dependencies, state, last_error,
                                       local_binding, edit_blocked)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PropertyDiagnostic, name, value_type, kind, declaration, layer, winner)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(LayoutCaptionEvidence, available, width, height, content_height, clipped, drawn,
                                       scrolling)

    inline void to_json(nlohmann::json &j, const AcceptedLayoutEvidence &v)
    {
        j = {
            {"declaration",      v.declaration     },
            {"submitted",        v.submitted       },
            {"available",        v.available       },
            {"inner",            v.inner           },
            {"content",          v.content         },
            {"desired",          v.desired         },
            {"slot",             v.slot            },
            {"content_box",      v.content_box     },
            {"scale",            v.scale           },
            {"flow",             v.flow            },
            {"scroll_offset",    v.scroll_offset   },
            {"scroll_extent",    v.scroll_extent   },
            {"scroll_viewport",  v.scroll_viewport },
            {"scroll_x",         v.scroll_x        },
            {"scroll_y",         v.scroll_y        },
            {"free_pan",         v.free_pan        },
            {"columns",          v.columns         },
            {"rows",             v.rows            },
            {"captions",         v.captions        },
            {"partial",          v.partial         },
            {"paint_compatible", v.paint_compatible}
        };
    }

    inline void from_json(const nlohmann::json &j, AcceptedLayoutEvidence &v)
    {
        j.at("declaration").get_to(v.declaration);
        j.at("submitted").get_to(v.submitted);
        auto point = [](const nlohmann::json &p)
        {
            return Point {p.at("x").is_null() ? std::numeric_limits<float>::infinity() : p.at("x").get<float>(),
                          p.at("y").is_null() ? std::numeric_limits<float>::infinity() : p.at("y").get<float>()};
        };
        v.available = point(j.at("available"));
        v.inner     = point(j.at("inner"));
        v.content   = point(j.at("content"));
        v.desired   = point(j.at("desired"));
        j.at("slot").get_to(v.slot);
        j.at("content_box").get_to(v.content_box);
        j.at("scale").get_to(v.scale);
        j.at("flow").get_to(v.flow);
        j.at("scroll_offset").get_to(v.scroll_offset);
        j.at("scroll_extent").get_to(v.scroll_extent);
        j.at("scroll_viewport").get_to(v.scroll_viewport);
        j.at("scroll_x").get_to(v.scroll_x);
        j.at("scroll_y").get_to(v.scroll_y);
        j.at("free_pan").get_to(v.free_pan);
        j.at("columns").get_to(v.columns);
        j.at("rows").get_to(v.rows);
        j.at("captions").get_to(v.captions);
        j.at("partial").get_to(v.partial);
        j.at("paint_compatible").get_to(v.paint_compatible);
    }
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(DiagnosticNode, id, parent, origin, measured, layout, style, presentation_style,
                                       style_motion_active, style_origins, style_contributions,
                                       style_contributions_partial, properties, bindings, bounds, clip, visibility,
                                       enabled, focused, error, has_layout, overlay)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PreviewStamp, revision, dependencies, frame)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PreviewLayout, node, stamp, flow, content, clip, local_scale, columns, rows)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(InputEvent, kind, position, key, modifiers, pressed, wheel, source, button,
                                       clicks, root_position, delta, repeat, text, selection_begin, selection_length)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PreviewInput, event, hit, stamp, handle)
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ExternalSemanticNode, id, parent, role, name, value, bounds, enabled, focused,
                                       focusable, invokable, editable)
} // namespace Simple::NativeGui

namespace Simple::Gpu
{
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SharedTextureInfo, device_uuid, width, height, memory_type, allocation_size)
}

namespace StudioCanvas
{
    using Json = nlohmann::json;
    using namespace Simple::NativeGui;

    struct Node
    {
        DiagnosticNode                     view;
        std::optional<PreviewLayout>       geometry;
        std::vector<GridTrack>             columns, rows;
        std::map<std::string, std::string> values;
    };
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Node, view, geometry, columns, rows, values)

    struct Frame
    {
        u64                                version {}, submitted {}, scene {};
        WindowId                           window {};
        PreviewStamp                       stamp;
        std::map<std::string, std::string> sources;
        std::vector<Node>                  nodes;
        Point                              size;
        bool                               running {}, picking {}, layout_partial {};
    };
    NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Frame, version, submitted, scene, window, stamp, sources, nodes, size, running,
                                       picking, layout_partial)

    // A renamed message can already be visible while the publisher still holds
    // the rename handle. MappedFile shares delete access on Windows.
    inline Json consume(const std::filesystem::path &path, u64 *bytes = nullptr)
    {
        Json message;
        {
            const Simple::MappedFile file(Simple::Path {path.native()});
            if (!file.is_opened())
            {
                throw std::runtime_error("无法读取画布消息 " + path.filename().string());
            }
            if (bytes)
            {
                *bytes += file.size();
            }
            const auto *first = static_cast<const char *>(file.data());
            message           = Json::parse(first, first + file.size());
        }
        std::filesystem::remove(path);
        return message;
    }

    inline size_t publish(const std::filesystem::path &directory, const std::string &name, const Json &value)
    {
        auto          temporary = directory / (name + ".pending");
        std::ofstream stream(temporary, std::ios::binary);
        const auto    text = value.dump();
        stream << text;
        stream.close();
        if (!stream)
        {
            throw std::runtime_error("无法写入画布消息");
        }
        std::filesystem::rename(temporary, directory / name);
        return text.size();
    }
} // namespace StudioCanvas
