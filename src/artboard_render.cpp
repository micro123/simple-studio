#include "artboards.hpp"
#include "profile.hpp"
#include "canvas_protocol.hpp"
#include <libsimple/image/image_asset.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <fstream>
#include <cmath>

namespace StudioProject
{
    using namespace StudioUi;
    namespace fs = std::filesystem;
    using Json   = nlohmann::json;

    Status validate_artboards(std::span<const ArtboardSpec> specs)
    {
        if (specs.empty() || specs.size() > 4)
        {
            return StudioProfile::invalid("需要1至4个画板");
        }
        std::set<str> keys;
        u64           bytes = 0;
        for (const auto &spec : specs)
        {
            if (spec.key.empty() || spec.key.size() > 64 || !keys.insert(spec.key).second || spec.name.empty() ||
                spec.name.size() > 128 || !spec.overrides.is_object())
            {
                return StudioProfile::invalid("画板身份、名称或配置无效");
            }
            if (spec.scale != 1 && spec.scale != 1.5f && spec.scale != 2)
            {
                return StudioProfile::invalid("模拟像素比例仅支持1/1.5/2");
            }
            for (const auto &[key, value] : spec.overrides.items())
            {
                if (key != "width" && key != "height" && key != "dark" && key != "language" && key != "sample" &&
                    key != "design_sample")
                {
                    return StudioProfile::invalid("画板只允许尺寸、主题、语言和样例覆盖");
                }
            }
            const auto checked = StudioProfile::parse(spec.overrides.dump());
            if (!checked)
            {
                return std::unexpected(checked.error());
            }
            const auto &width  = spec.overrides.value("width", Json(760));
            const auto &height = spec.overrides.value("height", Json(600));
            if (!width.is_number_integer() || !height.is_number_integer())
            {
                return StudioProfile::invalid("画板尺寸需要整数dp");
            }
            const auto w = width.get<s64>(), h = height.get<s64>();
            if (w < 128 || h < 128 || w > 4096 || h > 4096 || w * h > 2'000'000)
            {
                return StudioProfile::invalid("画板尺寸超出128..4096dp或200万平方dp");
            }
            const u64 pixels = u64(std::ceil(w * spec.scale)) * u64(std::ceil(h * spec.scale)) * 4;
            if (pixels > 32 * 1024 * 1024)
            {
                return StudioProfile::invalid("单板RGBA超过32MiB");
            }
            bytes += pixels;
        }
        if (bytes > 64 * 1024 * 1024)
        {
            return StudioProfile::invalid("全部画板RGBA超过64MiB");
        }
        return {};
    }

    Result<std::shared_ptr<ArtboardBatch>>
    render_artboards(fs::path root, fs::path executable, fs::path directory, str page, str component, Json config,
                     std::map<str, str> sources, std::vector<ArtboardSpec> specs, u64 generation, bool software,
                     StopToken stop, std::shared_ptr<ArtboardBatch> previous, std::optional<size_t> only)
    try
    {
        auto batch        = std::make_shared<ArtboardBatch>();
        batch->page       = page;
        batch->component  = component;
        batch->generation = generation;
        batch->frozen     = previous && only ? previous->frozen : std::make_shared<FrozenPreview>();
        auto &frozen      = *batch->frozen;
        if (!previous || !only)
        {
            frozen.directory = std::move(directory);
            frozen.content   = frozen.directory / "source";
            frozen.config    = std::move(config);
            frozen.sources   = std::move(sources);
            freeze_preview(root, frozen, {}, stop, 8 * 1024 * 1024);
            auto profile = fs::u8path(page);
            profile.replace_extension(".preview.json");
            std::ofstream(frozen.content / profile) << frozen.config.dump();
        }
        // Comparison conditions exclude GUI bytes and include every frozen resource identity.
        Json resources = Json::object();
        for (fs::recursive_directory_iterator it(frozen.content), end; it != end; ++it)
        {
            if (it->is_regular_file() && it->path().extension() != ".gui" &&
                !it->path().filename().string().starts_with(".scene-"))
            {
                resources[it->path().lexically_relative(frozen.content).generic_string()] =
                    Crypto::hex_encode(take(Crypto::sha256_file(Path {it->path().native()})));
            }
        }
        std::vector<ArtboardSpec> effective_specs = specs;
        for (auto &spec : effective_specs)
        {
            if (!spec.overrides.is_object())
            {
                continue;
            }
            if (!spec.overrides.contains("width"))
            {
                spec.overrides["width"] = frozen.config.value("width", Json(760));
            }
            if (!spec.overrides.contains("height"))
            {
                spec.overrides["height"] = frozen.config.value("height", Json(600));
            }
        }
        if (specs.empty() || specs.size() > 4)
        {
            throw std::runtime_error("需要1至4个画板");
        }
        std::set<str> keys;
        u64           valid_pixels = 0;
        for (const auto &spec : effective_specs)
        {
            if (spec.key.empty() || !keys.insert(spec.key).second)
            {
                throw std::runtime_error("画板身份重复或缺失");
            }
            if (validate_artboards(std::span(&spec, 1)))
            {
                valid_pixels += u64(std::ceil(spec.overrides.at("width").get<s64>() * spec.scale)) *
                                u64(std::ceil(spec.overrides.at("height").get<s64>() * spec.scale)) * 4;
            }
        }
        if (valid_pixels > 64 * 1024 * 1024)
        {
            throw std::runtime_error("全部画板RGBA超过64MiB");
        }
        size_t output_bytes = 0;
        for (const auto &spec : specs)
        {
            if (stop.stop_requested())
            {
                return std::unexpected(Error {ErrorKind::Cancelled, "studio.artboards", 0, "画板任务已取消"});
            }
            const auto board_index = batch->boards.size();
            if (previous && only && board_index != *only)
            {
                batch->boards.push_back(previous->boards.at(board_index));
                continue;
            }
            ArtboardImage board;
            board.spec = spec;
            const auto output =
                frozen.directory / ("view-" + std::to_string(generation) + "-" + std::to_string(batch->boards.size()));
            try
            {
                // Validate separately so a malformed scene remains a single failed card.
                take(validate_artboards(std::span(&effective_specs[batch->boards.size()], 1)));
                auto sidecar = frozen.content / (".scene-" + std::to_string(batch->boards.size()) + ".json");
                std::ofstream(sidecar) << spec.overrides.dump();
                if (output_bytes >= 80 * 1024 * 1024)
                {
                    throw std::runtime_error("画板产物累计超过80MiB");
                }
                board.view = render_static_preview(executable, frozen.content, output, page, component, software, stop,
                                                   sidecar, spec.scale, 80 * 1024 * 1024 - output_bytes);
                const auto png_bytes  = fs::file_size(output / "canvas.png");
                const auto json_bytes = fs::file_size(output / "view.json");
                if (png_bytes + json_bytes > 80 * 1024 * 1024 - output_bytes)
                {
                    throw std::runtime_error("画板产物累计超过80MiB");
                }
                std::vector<std::byte> encoded(png_bytes);
                std::ifstream          input(output / "canvas.png", std::ios::binary);
                input.read(reinterpret_cast<char *>(encoded.data()), encoded.size());
                if (!input)
                {
                    throw std::runtime_error("无法读取画板图片");
                }
                auto        inspected = take(Simple::Image::inspect(encoded));
                const auto &meta      = inspected.metadata();
                const auto  actual    = board.view.at("pixels").get<Point>();
                if (meta.width != actual.x || meta.height != actual.y ||
                    u64(meta.width) * meta.height * 4 > 32 * 1024 * 1024)
                {
                    throw std::runtime_error("画板实际像素与报告或预算不符");
                }
                board.image = take(Simple::Image::decode_poster(inspected));
                output_bytes += png_bytes + json_bytes;
                if (output_bytes > 80 * 1024 * 1024)
                {
                    throw std::runtime_error("画板产物累计超过80MiB");
                }
                DiagnosticSnapshot snapshot;
                snapshot.window                  = WindowId(board.view.at("window").get<u64>());
                snapshot.scene                   = board.view.at("scene").get<u64>();
                snapshot.frame.submitted         = board.view.at("frame").get<u64>();
                snapshot.layout_evidence_partial = board.view.at("layout_partial").get<bool>();
                snapshot.nodes                   = board.view.at("nodes").get<std::vector<DiagnosticNode>>();
                board.analysis                   = analyze_layout(snapshot);
                std::map<str, size_t> declarations;
                for (const auto &node : snapshot.nodes)
                {
                    if (!node.origin.source.file.empty())
                    {
                        ++declarations[node.origin.source.file + ":" + std::to_string(node.origin.source_begin)];
                    }
                }
                std::map<NodeId, str> paths;
                auto                 &ambiguous = board.ambiguous;
                for (const auto &node : snapshot.nodes)
                {
                    const auto key = paths[node.parent] + "/" + node.origin.type + " " + node.origin.name;
                    paths[node.id] = key;
                    if (node.origin.name.empty())
                    {
                        ++board.unmatched;
                        continue;
                    }
                    const auto stable = node.origin.source.file + ":" + node.origin.component + ":" + key;
                    if (declarations[node.origin.source.file + ":" + std::to_string(node.origin.source_begin)] > 1 ||
                        board.structure.contains(stable) || ambiguous.contains(stable))
                    {
                        board.structure.erase(stable);
                        ambiguous.insert(stable);
                    }
                    else
                    {
                        board.structure[stable] = Json {
                            {"layout",     node.layout},
                            {"style",      node.style },
                            {"visibility",
                             int(node.visibility)     }
                        }.dump();
                    }
                }
                for (const auto &issue : board.analysis.issues)
                {
                    const auto node = std::ranges::find(snapshot.nodes, issue.node, &DiagnosticNode::id);
                    if (node == snapshot.nodes.end())
                    {
                        continue;
                    }
                    const auto stable = node->origin.source.file + ":" + node->origin.component + ":" + paths[node->id];
                    if (board.structure.contains(stable))
                    {
                        board.problems[stable + ":" + std::to_string(int(issue.kind))].push_back(issue.detail);
                    }
                }
                for (auto &[key, issues] : board.problems)
                {
                    std::ranges::sort(issues);
                }
                auto effective = frozen.config;
                for (const auto &[key, value] : spec.overrides.items())
                {
                    effective[key] = value;
                }
                effective["width"]    = board.view.at("width");
                effective["height"]   = board.view.at("height");
                effective["dark"]     = effective.value("dark", false);
                effective["language"] = effective.value("language", str("en"));
                effective["sample"]   = effective.value("sample", Json::object());
                StudioProfile::apply_sample(effective, "");
                effective["font_size"]   = effective.value("font_size", 16.0);
                effective["font_family"] = effective.value("font_family", str("sans-serif"));
                board.conditions         = Json {
                    {"page",         page                         },
                    {"component",    component                    },
                    {"config",       effective                    },
                    {"resources",    resources                    },
                    {"scale",        board.view.at("scale")       },
                    {"pixels",       board.view.at("pixels")      },
                    {"logical_size", board.view.at("logical_size")},
                    {"renderer",
                     board.view.at(
                         "renderer")                              }
                }.dump();
            }
            catch (const std::exception &error)
            {
                board.error    = error.what();
                board.image    = {};
                board.view     = Json();
                board.analysis = {};
                board.structure.clear();
                board.problems.clear();
                board.ambiguous.clear();
                std::error_code ignored;
                fs::remove_all(output, ignored);
            }
            {
                std::error_code ignored;
                fs::remove_all(output, ignored);
            }
            batch->boards.push_back(std::move(board));
        }
        return batch;
    }
    catch (const std::exception &error)
    {
        return std::unexpected(Error {ErrorKind::InvalidState, "studio.artboards", 0, error.what()});
    }

    Artboards::~Artboards()
    {
        if (scope)
        {
            scope->request_stop();
        }
    }
} // namespace StudioProject
