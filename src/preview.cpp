#ifdef STUDIO_MARKDOWN_VIEW
#include <libsimple/native_gui/markdown_view.hpp>
#endif
#include "profile.hpp"
#include "preview.hpp"
#include "widgets.hpp"
#include <libsimple/image/image_asset.hpp>
#include <libsimple/image/png.hpp>
#include <libsimple/extras/crypto/crypto.hpp>
#include <libsimple/core/event/connection_group.hpp>
#include <libsimple/native_gui/image.hpp>
#include <libsimple/native_gui/layout_trace.hpp>
#include <libsimple/native_gui/preview_settings.hpp>
#include <libsimple/platform/system_font.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace
{
    using namespace StudioUi;
    using namespace Simple::NativeDesigner;
    using namespace std::chrono_literals;
    using Json   = nlohmann::json;
    namespace fs = std::filesystem;

    struct Check
    {
        str  name;
        bool allowed;
    };

    struct Plan
    {
        str                          page, entry;
        UiDocument                   document;
        std::vector<Check>           checks;
        std::vector<PreviewPreset>   presets;
        std::vector<PreviewSettings> settings;
        std::set<str>                bounds_checks;
        str                          ready_node;
        int                          ready_ms {};
        Json                         config;
        fs::path                     output, baseline;
    };

    Plan load_plan(const fs::path &path, bool empty_items)
    {
        std::ifstream stream(path);
        if (!stream)
        {
            throw std::runtime_error("无法读取预览计划 " + Path {path.native()}.path());
        }
        auto data = Json::parse(stream);
        if (empty_items)
        {
            data.at("sample")["items"] = Json::array();
        }
        const auto directory = fs::canonical(path.parent_path().empty() ? "." : path.parent_path());
        auto       page      = data.at("page").get<str>();
        auto       entry     = data.at("entry").get<str>();
        if (page.empty() || page.contains('\0') || entry.empty() || entry.contains('\0'))
        {
            throw std::runtime_error("页面或入口无效");
        }
        auto document = take(UiDocument::load(Path {(path.parent_path() / fs::u8path(page)).native()}));
        Plan plan {page, entry, take(document.freeze_imports())};
        plan.bounds_checks = data.value("check_bounds", std::set<str> {});
        plan.ready_node    = data.value("ready_node", str {});
        plan.ready_ms      = data.value("ready_ms", 1000);
        if (plan.ready_ms < 1 || plan.ready_ms > 5000)
        {
            throw std::runtime_error("ready_ms 范围为 1 至 5000");
        }
        const auto json = data.dump();
        plan.config     = {
            {"plan",
             Crypto::hex_encode(take(Crypto::sha256({reinterpret_cast<const u8 *>(json.data()), json.size()})))}
        };
        const auto &checks = data.at("checks");
        if (!checks.is_array() || checks.empty() || checks.size() > 32)
        {
            throw std::runtime_error("需要 1 到 32 个命名检查点");
        }
        std::set<str> names;
        for (const auto &check : checks)
        {
            auto name = check.at("node").get<str>();
            if (name.empty() || name.contains('\0') || !names.insert(name).second)
            {
                throw std::runtime_error("检查点名称为空或重复");
            }
            plan.checks.push_back({name, check.value("allow_truncation", false)});
        }
        const auto &widths = data.at("widths");
        if (!widths.is_array() || widths.size() != 2 || !widths[0].is_number_integer() ||
            !widths[1].is_number_integer() || widths[0] >= widths[1])
        {
            throw std::runtime_error("widths 需要从窄到宽的两档整数尺寸");
        }
        PreviewSettingsInput input;
        input.height      = data.at("height").dump();
        input.font_size   = data.at("font_size").dump();
        input.font_family = data.at("font_family").get<str>();
        input.scenario    = "custom";
        input.sample      = data.at("sample").dump();
        // Low bits select theme, language and width respectively.
        for (const auto &width : widths)
        {
            for (const auto *language : {"en", "zh-CN"})
            {
                for (bool dark : {false, true})
                {
                    input.width     = width.dump();
                    input.language  = language;
                    input.resources = take(StudioProfile::resources(directory, data, language, dark)).dump();
                    auto settings   = take(parse_preview_settings(input));
                    if (settings.width * settings.height > 2'000'000)
                    {
                        throw std::runtime_error("单个预览最多 200 万平方 dp");
                    }
                    plan.presets.push_back(
                        {std::format("{} dp   {}   {}", settings.width, input.language == "en" ? "英文" : "中文",
                                     dark ? "深色" : "浅色"),
                         input, dark});
                    plan.settings.push_back(std::move(settings));
                }
            }
        }
        return plan;
    }

    struct Finding
    {
        str                              name, kind {"review"}, reason {"没有同帧排版证据"};
        UiSourceLocation                 source;
        std::optional<LayoutTextMetrics> text;
    };

    Finding classify(const Check &check, const DiagnosticNode *node, const LayoutTrace &trace, bool scrolling)
    {
        Finding f {check.name};
        if (!node)
        {
            f.reason = "找不到命名控件";
            return f;
        }
        f.source = node->origin.source;
        if (!node->has_layout || trace.state != LayoutTraceState::Accepted || trace.runs.size() != 1 ||
            trace.runs_truncated)
        {
            return f;
        }
        f.text                    = trace.runs.front();
        // Clip intersection subtracts fractional endpoints. Ignore sub-pixel rounding noise.
        constexpr float tolerance = 0.001f;
        if (node->clip.width + tolerance < node->bounds.width || node->clip.height + tolerance < node->bounds.height)
        {
            f.reason = std::format("上级裁剪了控件边界 {}×{} → {}×{}", node->bounds.width, node->bounds.height,
                                   node->clip.width, node->clip.height);
        }
        else if (f.text->width > f.text->available + tolerance)
        {
            if (scrolling)
            {
                f.kind = "scroll";
            }
            else if (check.allowed)
            {
                f.kind = "expected";
            }
            else
            {
                f.kind = "overflow";
            }
            f.reason = std::format("超出 {:.1f} dp", f.text->width - f.text->available);
        }
        else if (f.text->clipped)
        {
            f.reason = "仅报告字形裁剪";
        }
        else
        {
            f.kind   = "fit";
            f.reason = "文字在可用宽度内";
        }
        return f;
    }

    // Cross-instance comparison uses source locations and parent order, never transient mount IDs.
    using Structure = std::vector<std::tuple<size_t, str, str, str, str, u32, u32, Visibility>>;

    Structure structure(const DiagnosticSnapshot &tree)
    {
        Structure                result;
        std::map<NodeId, size_t> indices;
        for (const auto &n : tree.nodes)
        {
            const auto &o = n.origin;
            indices[n.id] = result.size() + 1;
            result.emplace_back(indices[n.parent], o.component, o.type, o.name, o.source.file, o.source.line,
                                o.source.column, n.visibility);
        }
        return result;
    }

    struct Sample
    {
        std::shared_ptr<Platform::Image> image;
        Structure                        tree;
        bool                             uncertain {}, timed_out {};
        str                              comparison;
        bool                             changed {};
        std::vector<Finding>             findings;
        Json                             diagnostics = Json::array();
    };

    size_t difference(const Platform::Image &a, const Platform::Image &b)
    {
        if (a.width != b.width || a.height != b.height)
        {
            throw std::runtime_error("同尺寸配置的像素尺寸不一致");
        }
        size_t changed {};
        for (size_t i = 0; i < a.pixels.size(); i += 4)
        {
            changed += !std::equal(a.pixels.begin() + i, a.pixels.begin() + i + 4, b.pixels.begin() + i);
        }
        return changed;
    }

    class Batch
    {
        Application            &app;
        std::array<Window *, 2> windows {};
        Window                 *window {};
        size_t                  index {}, checkpoint {};
        ScreenshotId            request {};
        u64                     trace_id {};
        NodeId                  node {};
        bool                    scrolling {};
        SteadyTimePoint         deadline, ready_deadline;
        bool                    waiting {};

        void render()
        {
            const auto &settings = plan.settings[index];
            const auto  dark     = plan.presets[index].dark;
            window               = windows[index / 4];
            const auto colors    = fluent_palette(dark);
            take(window->set_theme(
                {.foreground = colors.text, .font_size = settings.font_size, .font_family = settings.font_family}));
            take(window->set_background(colors.canvas));
            auto  context = take(make_preview_context(settings, dark));
            auto  root    = take(plan.document.instantiate(*window, plan.entry, std::move(context.ui)));
            auto *target  = root->named(plan.checks[checkpoint].name);
            window->set_root(std::move(root));
            node           = target ? target->id() : 0;
            deadline       = SteadyClock::now() + 5s;
            waiting        = !plan.ready_node.empty() && !samples[index].timed_out;
            ready_deadline = SteadyClock::now() + std::chrono::milliseconds(plan.ready_ms);
            if (target)
            {
                const auto *text = dynamic_cast<TextBlock *>(target);
                scrolling        = text && text->get_value(TextBlock::ScrollOnOverflowProperty) &&
                                   !text->get_value(TextBlock::WrapProperty);
                trace_id         = take(start_layout_trace(*window, take(window->inspect()).scene, node, deadline));
            }
            request = take(window->request_screenshot());
        }

    public:
        Plan                  plan;
        std::array<Sample, 8> samples;

        Batch(Application &host, Plan input): app(host), plan(std::move(input))
        {
            const auto &family = plan.settings.front().font_family;
            auto        font   = take(resolve_system_font(family, U"中文"));
            if (!plan.output.empty())
            {
                plan.config["font"] = Crypto::hex_encode(take(Crypto::sha256_file(font.path)));
                plan.config["face"] = font.face_index;
            }
            auto face = take(app.text_service().load_font_file(
                font.path.to_string(), family, Platform::Text::FontStyle::Normal, 400, false, font.face_index));
            for (size_t i = 0; i < windows.size(); ++i)
            {
                WindowOptions options;
                options.window.visible         = false;
                options.window.width           = plan.settings[i * 4].width;
                options.window.height          = plan.settings[i * 4].height;
                options.keep_application_alive = false;
                windows[i]                     = take(app.create_window(options));
                windows[i]->set_animations_enabled(false);
                take(windows[i]->set_font(face));
            }
            render();
        }

        bool next()
        {
            auto shot = take(window->take_screenshot(request));
            if (!shot)
            {
                if (SteadyClock::now() >= deadline)
                {
                    throw std::runtime_error("等待隐藏窗口截图超时");
                }
                return false;
            }
            const auto &settings = plan.settings[index];
            if (shot->logical_size.x != settings.width || shot->logical_size.y != settings.height)
            {
                throw std::runtime_error("实际客户区尺寸与预设不符");
            }
            auto tree = take(window->inspect());
            if (waiting)
            {
                const bool ready = std::ranges::count_if(tree.nodes,
                                                         [&](const auto &n)
                                                         {
                                                             return n.origin.name == plan.ready_node && n.has_layout &&
                                                                    n.clip.width > 0 && n.clip.height > 0;
                                                         }) == 1 &&
                                   !tree.truncated && tree.frame.submitted == shot->frame.submitted;
                if (!ready && SteadyClock::now() < ready_deadline)
                {
                    request = take(window->request_screenshot());
                    return false;
                }
                if (!ready)
                {
                    samples[index].timed_out = samples[index].uncertain = true;
                }
            }
            auto  trace    = node ? take(read_layout_trace(*window, trace_id)) : LayoutTrace {};
            auto &sample   = samples[index];
            auto  topology = structure(tree);
            // D2 captures one named node per accepted layout. Combine only reproducible renders.
            if (!checkpoint)
            {
                sample.image = std::make_shared<Platform::Image>(std::move(shot->pixels));
                sample.tree  = std::move(topology);
                for (auto &part : tree.nodes)
                {
                    auto issue = [&](const str &kind, const UiSourceLocation &where, const str &property)
                    {
                        sample.diagnostics.push_back({
                            {"kind",     kind                        },
                            {"file",     Path {where.file}.filename()},
                            {"line",     where.line                  },
                            {"column",   where.column                },
                            {"node",     part.origin.name            },
                            {"property", property                    }
                        });
                    };
                    if (part.has_layout && plan.bounds_checks.contains(part.origin.name) &&
                        (part.clip.width + .01f < part.bounds.width || part.clip.height + .01f < part.bounds.height))
                    {
                        issue("clipped", part.origin.source, {});
                    }
                    for (auto &binding : part.bindings)
                    {
                        if (binding.last_error)
                        {
                            issue("binding", binding.source, binding.property);
                        }
                    }
                }
            }
            else if (sample.tree != topology || sample.image->pixels != shot->pixels.pixels)
            {
                sample.uncertain = true;
            }
            if (tree.truncated || tree.frame.submitted != shot->frame.submitted ||
                (node && trace.submitted != shot->frame.submitted))
            {
                sample.uncertain = true;
            }
            auto found = std::ranges::find(tree.nodes, node, &DiagnosticNode::id);
            auto finding =
                classify(plan.checks[checkpoint], found == tree.nodes.end() ? nullptr : &*found, trace, scrolling);
            if (sample.timed_out)
            {
                finding.reason = "等待就绪超时，不能判定回归";
            }
            sample.findings.push_back(std::move(finding));
            if (++checkpoint == plan.checks.size())
            {
                checkpoint = 0;
                if (++index == samples.size())
                {
                    return true;
                }
            }
            render();
            return false;
        }
    };

    str verdict(const Finding &finding)
    {
        if (finding.kind == "scroll")
        {
            return "正常滚动";
        }
        if (finding.kind == "expected")
        {
            return "预期省略";
        }
        if (finding.kind == "overflow")
        {
            return "文字超宽";
        }
        if (finding.kind == "fit")
        {
            return "宽度足够";
        }
        return "人工复核";
    }

    void save_snapshot(Batch &batch)
    {
        const auto &plan = batch.plan;
        if (plan.output.empty())
        {
            return;
        }
        Json previous;
        if (!plan.baseline.empty())
        {
            std::ifstream file(plan.baseline / "report.json");
            if (!file || !(file >> previous) || previous.at("samples").size() != 8)
            {
                throw std::runtime_error("基线报告不完整");
            }
        }
        if (!fs::create_directory(plan.output))
        {
            throw std::runtime_error("快照目录已存在，未覆盖");
        }
        Json report = {
            {"config",  plan.config                },
            {"entry",   plan.entry                 },
            {"page",    Path {plan.page}.filename()},
            {"samples", Json::array()              }
        };
        auto save = [&](str name, const auto &pixels, u32 w, u32 h)
        {
            auto          bytes = take(Simple::Image::encode_png(pixels, w, h));
            std::ofstream file(plan.output / name, std::ios::binary);
            file.exceptions(std::ios::failbit | std::ios::badbit);
            file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
            file.close();
        };
        for (size_t i = 0; i < batch.samples.size(); ++i)
        {
            auto      &sample = batch.samples[i];
            auto      &img    = *sample.image;
            const auto file   = std::format("{}.png", i);
            save(file, img.pixels, img.width, img.height);
            Json tree = Json::array(), checks = Json::array();
            for (const auto &[parent, component, type, name, path, line, column, visible] : sample.tree)
            {
                tree.push_back(
                    {parent, component, type, name, Path {path}.filename(), line, column, unsigned(visible)});
            }
            for (const auto &f : sample.findings)
            {
                checks.push_back({
                    {"node",   f.name                              },
                    {"file",   Path {f.source.file}.filename()     },
                    {"line",   f.source.line                       },
                    {"column", f.source.column                     },
                    {"kind",   sample.uncertain ? "review" : f.kind}
                });
            }
            Json row = {
                {"index",       i                   },
                {"preset",      plan.presets[i].name},
                {"tree",        tree                },
                {"checks",      checks              },
                {"diagnostics", sample.diagnostics  },
                {"ready",       !sample.uncertain   },
                {"timeout",     sample.timed_out    },
                {"image",       file                },
                {"width",       img.width           },
                {"height",      img.height          }
            };
            if (!previous.is_null())
            {
                const auto &old = previous.at("samples").at(i);
                if (sample.uncertain || !old.at("ready").get<bool>() || previous.at("config") != plan.config ||
                    old.at("index") != i || old.at("preset") != plan.presets[i].name || old.at("width") != img.width ||
                    old.at("height") != img.height)
                {
                    sample.uncertain  = true;
                    sample.comparison = sample.timed_out ? "就绪超时" : "基线条件不一致";
                    row["comparison"] = "review";
                }
                else
                {
                    auto path = plan.baseline / file;
                    auto size = fs::file_size(path);
                    if (size > 64u * 1024 * 1024)
                    {
                        throw std::runtime_error("基线图片过大");
                    }
                    std::vector<std::byte> bytes(size);
                    std::ifstream          input(path, std::ios::binary);
                    if (!input.read(reinterpret_cast<char *>(bytes.data()), size))
                    {
                        throw std::runtime_error("无法读取基线图片");
                    }
                    auto frame = take(Simple::Image::decode_poster(take(Simple::Image::inspect(bytes))));
                    if (frame.width != img.width || frame.height != img.height)
                    {
                        throw std::runtime_error("基线图片与报告尺寸不符");
                    }
                    auto   diff = img.pixels;
                    size_t changed {};
                    for (size_t j = 0; j < diff.size(); j += 4)
                    {
                        bool equal = std::equal(diff.begin() + j, diff.begin() + j + 4, frame.pixels.begin() + j);
                        changed += !equal;
                        diff[j]     = equal ? std::byte {24} : std::byte {255};
                        diff[j + 1] = equal ? std::byte {30} : std::byte {142};
                        diff[j + 2] = equal ? std::byte {40} : std::byte {62};
                        diff[j + 3] = std::byte {255};
                    }
                    bool structure_changed = old.at("tree") != tree;
                    sample.changed         = changed || structure_changed || old.at("checks") != checks;
                    sample.comparison =
                        std::format("基线差异 {} px{}", changed, structure_changed ? " · 结构变化" : "");
                    row["comparison"]        = sample.changed ? "changed" : "same";
                    row["changed_pixels"]    = changed;
                    row["structure_changed"] = structure_changed;
                    row["checks_changed"]    = old.at("checks") != checks;
                    if (changed)
                    {
                        auto name = std::format("diff-{}.png", i);
                        save(name, diff, img.width, img.height);
                        row["diff"] = name;
                    }
                }
            }
            report["samples"].push_back(std::move(row));
        }
        std::ofstream manifest(plan.output / "report.json");
        manifest.exceptions(std::ios::failbit | std::ios::badbit);
        manifest << report.dump(2) << '\n';
        manifest.close();
    }

    class Review
    {
        Application    &app;
        Batch          &batch;
        bool            verbose;
        FluentPalette   colors;
        ConnectionGroup links;

        struct Row
        {
            Button    *button;
            Container *marker;
            TextBlock *result;
        };

        std::array<Row, 8>    choices {};
        bool                  light_theme;
        TextBlock            *title {}, *status {}, *comparison {}, *location {}, *metrics {};
        ImageView            *image {};
        size_t                selected {}, check {};
        bool                  ready {};
        std::array<size_t, 8> language_delta {}, theme_delta {};

        Button *button(Container &parent, str text, Layout layout, auto action)
        {
            auto *b = add<Button>(parent, layout, std::move(text));
            b->set_wrap(false);
            auto caption = std::make_unique<TextBlock>(b->text());
            caption->set_wrap(false);
            take(caption->set_layout(
                {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
            take(b->set_content(std::move(caption)));
            take(apply_fluent_button(*b, colors, false));
            take(b->set_named_styles({
                {.foreground = colors.text, .background = colors.canvas, .accent = colors.accent, .border_width = 0}
            }));
            take(links.add(b->clicked.connect(std::move(action))));
            return b;
        }

        void highlight(size_t i, bool active)
        {
            auto &row = choices[i];
            take(row.button->set_named_styles({
                {.foreground   = colors.text,
                 .background   = active ? colors.info_surface : colors.surface,
                 .accent       = colors.accent,
                 .border_width = 0}
            }));
            take(row.button->set_condition_style(VisualState::Hover,
                                                 {.background = active ? colors.info_surface : colors.hover}));
            take(row.marker->set_style({
                .background = active ? colors.accent : Color {0, 0, 0, 0}
            }));
        }

        void build_choices(Container &list)
        {
            for (size_t i = 0; i < choices.size(); ++i)
            {
                const auto &preset = batch.plan.presets[i];
                if (i % 4 == 0)
                {
                    const auto &settings = batch.plan.settings[i];
                    auto       *group    = add<Container>(list,
                                                          {
                                                              .height  = 38,
                                                              .padding = {10, 0},
                                                              .gap     = 10
                    },
                                                          Flow::Row);
                    label(*group, i ? "宽屏" : "窄屏", colors.text, 15, 600,
                          {.flex = 1, .vertical_alignment = Alignment::Center});
                    label(*group, std::format("{} × {} dp", settings.width, settings.height), colors.secondary_text, 14,
                          400, {.vertical_alignment = Alignment::Center});
                }
                auto *choice = add<Button>(list,
                                           {
                                               .padding    = {0, 0, 12, 0},
                                               .max_height = 52
                },
                                           preset.name);
                auto  cells  = std::make_unique<Container>(Flow::Row);
                take(cells->set_layout({.gap = 10, .flex = 1}));
                auto *marker =
                    add<Container>(*cells, {.width = 3, .height = 22, .vertical_alignment = Alignment::Center});
                take(marker->set_corner_radius(2));
                label(*cells, preset.preview.language == "en" ? "英文" : "中文", colors.text, 15, 500,
                      {.width = 56, .vertical_alignment = Alignment::Center});
                auto *swatch =
                    add<Container>(*cells, {.width = 12, .height = 12, .vertical_alignment = Alignment::Center});
                take(swatch->set_style({.background   = fluent_palette(preset.dark).surface,
                                        .border       = colors.secondary_text,
                                        .border_width = 1}));
                take(swatch->set_corner_radius(6));
                label(*cells, preset.dark ? "深色" : "浅色", colors.secondary_text, 15, 400,
                      {.flex = 1, .vertical_alignment = Alignment::Center});
                auto *result = label(*cells, "等待中", colors.secondary_text, 14, 500,
                                     {.width = 54, .vertical_alignment = Alignment::Center});
                take(choice->set_content(std::move(cells)));
                take(choice->set_corner_radius(6));
                take(choice->set_condition_style(VisualState::Pressed, {.background = colors.pressed}));
                take(links.add(choice->clicked.connect(
                    [this, i]
                    {
                        select(i, check);
                    })));
                choices[i] = {choice, marker, result};
                highlight(i, false);
            }
        }

        bool same_tree(size_t index) const
        {
            const auto &tree = batch.samples[index].tree;
            return tree == batch.samples[index ^ 4].tree && tree == batch.samples[index ^ 2].tree &&
                   tree == batch.samples[index ^ 1].tree;
        }

        void select(size_t index, size_t point)
        {
            if (!ready)
            {
                return;
            }
            highlight(selected, false);
            selected = index;
            check    = point;
            highlight(selected, true);
            const auto &sample   = batch.samples[index];
            const auto &f        = sample.findings[point];
            const auto &pixels   = sample.image;
            const auto &settings = batch.plan.settings[index];
            take(image->set_layout({.max_width            = float(settings.width),
                                    .max_height           = float(settings.height),
                                    .horizontal_alignment = Alignment::Center,
                                    .vertical_alignment   = Alignment::Center}));
            take(image->set_frame({.owner  = pixels,
                                   .pixels = pixels->pixels,
                                   .width  = pixels->width,
                                   .height = pixels->height,
                                   .stride = pixels->stride}));
            take(title->set_text(
                std::format("{}    ·    {} × {} px", batch.plan.presets[index].name, pixels->width, pixels->height)));
            take(comparison->set_text(std::format("控件树 {}    ·    切换语言差异 {} px    ·    切换主题差异 {} px",
                                                  same_tree(index) ? "一致" : "有变化，请复核", language_delta[index],
                                                  theme_delta[index])));
            if (!sample.comparison.empty())
            {
                take(comparison->set_text(std::format("{}    ·    语言差异 {} px    ·    主题差异 {} px",
                                                      sample.comparison, language_delta[index], theme_delta[index])));
            }
            const auto file = Path {f.source.file}.filename();
            const auto source =
                f.source.line ? std::format("{}:{}:{}", file, f.source.line, f.source.column) : "声明未知";
            take(location->set_text(std::format("{}/{}    {}    ·    {}    ·    {}", point + 1, sample.findings.size(),
                                                f.name, source, sample.uncertain ? "人工复核" : verdict(f))));
            auto evidence = f.reason;
            if (f.text)
            {
                evidence +=
                    std::format("    ·    排版 {:.1f} dp    /    可用 {:.1f} dp", f.text->width, f.text->available);
            }
            if (sample.uncertain)
            {
                evidence = "重复渲染不一致或证据不完整，请人工复核";
            }
            take(metrics->set_text(evidence));
            if (verbose)
            {
                std::cout << std::format("preview selected={} check={} node={}\n", selected, point, f.name)
                          << std::flush;
            }
        }

        void finish()
        {
            save_snapshot(batch);
            size_t overflows {}, reviews {};
            for (size_t i = 0; i < 8; ++i)
            {
                auto       &s      = batch.samples[i];
                const auto &preset = batch.plan.presets[i];
                const bool  same   = same_tree(i);
                language_delta[i]  = difference(*s.image, *batch.samples[i ^ 2].image);
                theme_delta[i]     = difference(*s.image, *batch.samples[i ^ 1].image);
                bool review        = s.uncertain || !same || s.changed || !s.diagnostics.empty();
                bool overflow      = false;
                Json checks        = Json::array();
                for (const auto &f : s.findings)
                {
                    review |= f.kind == "review";
                    overflow |= !s.uncertain && f.kind == "overflow";
                    if (!verbose)
                    {
                        continue;
                    }
                    Json item = {
                        {"node",   f.name                         },
                        {"kind",   s.uncertain ? "review" : f.kind},
                        {"file",   f.source.file                  },
                        {"line",   f.source.line                  },
                        {"column", f.source.column                }
                    };
                    if (f.text && !s.uncertain)
                    {
                        item["reason"]    = f.reason;
                        item["available"] = f.text->available;
                        item["width"]     = f.text->width;
                        item["clipped"]   = f.text->clipped;
                    }
                    checks.push_back(std::move(item));
                }
                overflows += overflow;
                reviews += review;
                const str  outcome = s.changed ? "有变化" : review ? "待复核" : overflow ? "超宽" : "正常";
                const auto warn    = light_theme ? Color {.65f, .25f, .04f, 1} : Color {1, .73f, .46f, 1};
                auto      &row     = choices[i];
                take(row.button->set_text(preset.name + " " + outcome));
                take(row.result->set_text(outcome));
                take(row.result->set_style({.foreground  = review || overflow ? warn : colors.secondary_text,
                                            .font_size   = 14,
                                            .font_weight = 500}));
                if (verbose)
                {
                    Json record = {
                        {"index",           i                            },
                        {"page",            batch.plan.page              },
                        {"entry",           batch.plan.entry             },
                        {"width",           batch.plan.settings[i].width },
                        {"height",          batch.plan.settings[i].height},
                        {"language",        preset.preview.language      },
                        {"dark",            preset.dark                  },
                        {"checks",          checks                       },
                        {"review",          review                       },
                        {"same_tree",       same                         },
                        {"language_pixels", language_delta[i]            },
                        {"theme_pixels",    theme_delta[i]               }
                    };
                    std::cout << record.dump() << '\n';
                }
            }
            take(status->set_text(std::format("8 组完成    ·    {} 组超宽    ·    {} 组待复核", overflows, reviews)));
            ready = true;
            select(0, 0);
        }

    public:
        str error;

        Review(Application &host, Batch &input, bool light, bool log, bool snapshot_only)
            : app(host), batch(input), verbose(log), colors(fluent_palette(!light)), light_theme(light)
        {
            auto &window = app.window();
            take(window.set_theme(
                {.foreground = colors.text, .border = colors.border, .accent = colors.accent, .font_size = 15}));
            take(window.set_background(colors.canvas));
            auto root = std::make_unique<Container>(Flow::Grid);
            take(root->set_grid_columns({GridTrack::star()}));
            take(root->set_grid_rows({GridTrack::pixels(38), GridTrack::star(), GridTrack::pixels(22)}));
            take(root->set_layout({.padding = 22, .gap = 16}));
            auto *bar = add<Container>(*root, {.height = 38, .gap = 18}, Flow::Row);
            label(*bar, "Simple Studio", colors.text, 23, 700, {.vertical_alignment = Alignment::Center});
            label(*bar, "批量预览", colors.accent, 16, 500, {.flex = 1, .vertical_alignment = Alignment::Center});
            status = label(*bar, "正在渲染 8 组配置…", colors.text, 15, 500, {.vertical_alignment = Alignment::Center});
            auto *content = add<Container>(*root, {.gap = 16}, Flow::Grid);
            take(content->set_grid_columns({GridTrack::pixels(288), GridTrack::star()}));
            take(content->set_grid_rows({GridTrack::star()}));
            auto *list = add<Container>(*content, {.padding = 16, .gap = 4}, Flow::Grid);
            take(list->set_grid_columns({GridTrack::star()}));
            std::vector<GridTrack> rows {GridTrack::automatic(), GridTrack::automatic()};
            for (int width = 0; width < 2; ++width)
            {
                rows.push_back(GridTrack::pixels(38));
                rows.insert(rows.end(), 4, GridTrack::star());
            }
            take(list->set_grid_rows(std::move(rows)));
            take(list->set_style({.background = colors.surface}));
            take(list->set_corner_radius(10));
            label(*list, "预览配置", colors.text, 18, 600,
                  {
                      .margin = {10, 2, 10, 0}
            });
            label(*list, batch.plan.page + "   /   " + batch.plan.entry, colors.secondary_text, 14, 400,
                  {
                      .margin = {10, 0, 10, 9}
            })
                ->set_scroll_on_overflow(true);
            build_choices(*list);
            auto *panel = add<Container>(*content, {.padding = 18, .gap = 14}, Flow::Grid);
            take(panel->set_grid_columns({GridTrack::star()}));
            take(panel->set_grid_rows({GridTrack::automatic(), GridTrack::star(), GridTrack::automatic(),
                                       GridTrack::pixels(38), GridTrack::automatic(), GridTrack::pixels(38)}));
            take(panel->set_style({.background = colors.surface}));
            take(panel->set_corner_radius(10));
            title = label(*panel, "正在采集截图", colors.text, 18, 600);
            image = add<ImageView>(*panel, {});
            take(image->set_stretch(Stretch::Uniform));
            comparison = label(*panel, "", colors.secondary_text, 14);
            comparison->set_scroll_on_overflow(true);
            auto *tools = add<Container>(*panel, {.height = 38, .gap = 10}, Flow::Row);
            for (auto [mask, text] : {
                     std::pair {4, "切换宽度"},
                      std::pair {2, "切换语言"},
                      std::pair {1, "切换主题"}
            })
            {
                button(*tools, text, {.padding = 6, .flex = 1},
                       [this, mask]
                       {
                           select(selected ^ mask, check);
                       });
            }
            auto *detail = add<Container>(*panel, {.padding = 14, .gap = 9});
            take(detail->set_style({.background = colors.canvas}));
            location = label(*detail, "", colors.info_text, 16, 600);
            metrics  = label(*detail, "", colors.text, 15);
            location->set_scroll_on_overflow(true);
            metrics->set_scroll_on_overflow(true);
            auto *nav  = add<Container>(*panel, {.height = 38, .gap = 10}, Flow::Row);
            auto  prev = [this]
            {
                select(selected, (check + batch.plan.checks.size() - 1) % batch.plan.checks.size());
            };
            auto next = [this]
            {
                select(selected, (check + 1) % batch.plan.checks.size());
            };
            button(*nav, "上一项", {.width = 110, .padding = 6}, prev);
            button(*nav, "下一项", {.width = 110, .padding = 6}, next);
            label(*root, "Alt + ↑ / ↓   切换配置        Alt + ← / →   切换检查点        Ctrl + Q   退出",
                  colors.secondary_text, 14);
            window.set_root(std::move(root));
            auto shortcut = [&](str key, auto action)
            {
                take(links.add(window.register_shortcut(take(KeyGesture::parse(key)), action)));
            };
            shortcut("Alt+Up",
                     [this]
                     {
                         select((selected + 7) % 8, check);
                     });
            shortcut("Alt+Down",
                     [this]
                     {
                         select((selected + 1) % 8, check);
                     });
            shortcut("Alt+Left", prev);
            shortcut("Alt+Right", next);
            shortcut("Ctrl+Q",
                     [this]
                     {
                         app.request_close();
                     });
            take(app.set_checkpoint_interval(5ms));
            take(links.add(app.updating.connect(
                [this, snapshot_only]
                {
                    if (ready || !error.empty())
                    {
                        return;
                    }
                    try
                    {
                        if (batch.next())
                        {
                            take(app.set_checkpoint_interval(std::nullopt));
                            finish();
                            if (snapshot_only)
                            {
                                app.request_close();
                            }
                        }
                    }
                    catch (const std::exception &e)
                    {
                        error = e.what();
                        app.request_close();
                    }
                })));
        }
    };
} // namespace

int run_preview(const std::string &file, bool light, bool verbose, const std::string &output,
                const std::string &baseline, bool snapshot_only, bool empty_items)
{
    take(register_ui_controls());
#ifdef STUDIO_MARKDOWN_VIEW
    take(register_markdown_view());
#endif
    take(register_preview_models());
    auto plan     = load_plan(fs::u8path(file), empty_items);
    plan.output   = fs::u8path(output);
    plan.baseline = fs::u8path(baseline);
    ApplicationOptions options;
    options.window.visible                  = !snapshot_only;
    options.window.title                    = "Simple Studio - Preview";
    options.window.width                    = 1080;
    options.window.height                   = 730;
    options.window.size_constraints.minimum = {960, 680};
    options.rendering                       = take(software_backend());
    const auto ui_face                      = take(resolve_system_font("Noto Sans CJK SC", U"中文"));
    options.default_font                    = Platform::Text::FontRegistration {.path       = ui_face.path.to_string(),
                                                                                .family     = "Studio UI",
                                                                                .face_index = ui_face.face_index};
    auto app                                = take(Application::create(std::move(options)));
    str  error;
    {
        Batch  batch(*app, std::move(plan));
        Review review(*app, batch, light, verbose, snapshot_only);
        take(app->run());
        error = review.error;
    }
    take(app->shutdown());
    if (!error.empty())
    {
        throw std::runtime_error(error);
    }
    return 0;
}
