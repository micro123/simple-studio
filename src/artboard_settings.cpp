#include "workbench.hpp"
#include "artboards.hpp"
#include "profile.hpp"
#include <charconv>

namespace StudioProject
{
    using namespace StudioUi;
    using Json = nlohmann::json;

    static str choice(const ComboBox &box)
    {
        return box.selection().empty() ? str {} : box.selection().front().key;
    }

    void Workbench::load_artboard_settings()
    {
        auto       &ui   = *artboards;
        const auto &spec = ui.editing.at(ui.editing_index);
        take(ui.name->set_text(spec.name));
        take(ui.width->set_text(std::to_string(spec.overrides.value("width", ui.config.value("width", 760)))));
        take(ui.height->set_text(std::to_string(spec.overrides.value("height", ui.config.value("height", 600)))));
        take(ui.language->set_text(spec.overrides.value("language", ui.config.value("language", str("en")))));
        const auto scale = std::format("{}", spec.scale);
        take(ui.scale->set_selection({
            {scale, scale}
        }));
        const str theme = spec.overrides.value("dark", ui.config.value("dark", false)) ? "dark" : "light";
        take(ui.theme->set_selection({
            {theme, theme}
        }));
        auto mode = spec.overrides.value("design_sample", str {});
        if (mode.empty())
        {
            mode = "project";
        }
        take(ui.sample_mode->set_selection({
            {mode, mode}
        }));
        take(ui.configuration->set_text(
            spec.overrides.value("sample", ui.config.value("sample", Json::object())).dump(2)));
    }

    Status Workbench::store_artboard_settings()
    {
        auto      &ui      = *artboards;
        auto       spec    = ui.editing.at(ui.editing_index);
        const auto integer = [](const str &text) -> Result<int>
        {
            int value {};
            auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc {} || end != text.data() + text.size())
            {
                return StudioProfile::invalid("尺寸需要128至4096的整数dp");
            }
            return value;
        };
        auto width = integer(ui.width->buffer().text()), height = integer(ui.height->buffer().text());
        if (!width)
        {
            return std::unexpected(width.error());
        }
        if (!height)
        {
            return std::unexpected(height.error());
        }
        auto sample = StudioProfile::parse_object(ui.configuration->buffer().text());
        if (!sample)
        {
            return std::unexpected(sample.error());
        }
        spec.name      = ui.name->buffer().text();
        spec.scale     = choice(*ui.scale) == "2" ? 2 : choice(*ui.scale) == "1.5" ? 1.5f : 1;
        spec.overrides = {
            {"width",    *width                      },
            {"height",   *height                     },
            {"dark",     choice(*ui.theme) == "dark" },
            {"language", ui.language->buffer().text()},
            {"sample",   *sample                     }
        };
        const auto mode                 = choice(*ui.sample_mode);
        spec.overrides["design_sample"] = mode == "project" ? "" : mode;
        auto valid                      = validate_artboards(std::span(&spec, 1));
        if (!valid)
        {
            return valid;
        }
        ui.editing[ui.editing_index] = std::move(spec);
        return {};
    }

    void Workbench::show_artboard_settings()
    {
        auto &ui = *artboards;
        if (!ui.settings)
        {
            ui.settings = add<FormFlyout>(*body, {});
            take(ui.settings->set_title("场景设置"));
            take(ui.settings->set_automation_id("ArtboardSettings"));
            take(ui.settings->set_apply_text("应用场景"));
            take(ui.settings->set_cancel_text("取消"));
            take(ui.settings->set_layout({.width = 640, .padding = 20, .max_height = 660}));
            take(ui.settings->set_style({.foreground = colors.text,
                                         .background = colors.surface,
                                         .border     = colors.border,
                                         .accent     = colors.accent}));
            take(ui.settings->set_options(
                {.mode = OverlayMode::Modal, .placement = OverlayPlacement::Centered, .dismiss_on_outside = false}));
            auto      &content = ui.settings->body();
            const auto style   = [this](Control &control)
            {
                take(control.set_corner_radius(4));
                take(control.set_style({.foreground   = colors.text,
                                        .background   = colors.canvas,
                                        .border       = colors.border,
                                        .accent       = colors.accent,
                                        .border_width = 1}));
            };
            const auto combo = [&](Container &parent, const str &id, std::vector<LookupEntry> entries)
            {
                auto *box = add<ComboBox>(parent, {
                                                      .height  = 36,
                                                      .padding = {10, 6}
                });
                style(*box);
                take(box->set_automation_id(id));
                take(box->set_options({.entries = std::move(entries)}));
                return box;
            };
            label(content, "画板", colors.secondary_text);
            ui.selector  = combo(content, "ArtboardSelector", {});
            auto *fields = add<Container>(content, {.gap = 12}, Flow::Grid);
            take(fields->set_grid_columns({GridTrack::star(), GridTrack::star()}));
            const auto field = [&](str title, str id, unsigned row, unsigned column)
            {
                auto *cell = add<Container>(*fields, {.gap = 4, .row = row, .column = column});
                label(*cell, title, colors.secondary_text);
                auto *edit = add<TextBox>(*cell, {
                                                     .height  = 36,
                                                     .padding = {10, 6}
                });
                style(*edit);
                take(edit->set_automation_id(id));
                return edit;
            };
            ui.name     = field("名称", "ArtboardName", 0, 0);
            ui.language = field("语言", "ArtboardLanguage", 0, 1);
            ui.width    = field("宽度 dp", "ArtboardWidth", 1, 0);
            ui.height   = field("高度 dp", "ArtboardHeight", 1, 1);
            auto *scale = add<Container>(*fields, {.gap = 4, .row = 2, .column = 0});
            label(*scale, "模拟像素比例", colors.secondary_text);
            ui.scale    = combo(*scale, "ArtboardScale",
                                {
                                    {"1",   str("1"),   "1×"  },
                                    {"1.5", str("1.5"), "1.5×"},
                                    {"2",   str("2"),   "2×"  }
            });
            auto *theme = add<Container>(*fields, {.gap = 4, .row = 2, .column = 1});
            label(*theme, "主题", colors.secondary_text);
            ui.theme = combo(*theme, "ArtboardTheme",
                             {
                                 {"light", str("light"), "浅色"},
                                 {"dark",  str("dark"),  "深色"}
            });
            label(content, "样例数据 JSON · 仅用于隔离设计预览", colors.secondary_text);
            std::vector<LookupEntry> modes;
            for (const auto &[key, title] : StudioProfile::sample_modes)
            {
                const auto id = key.empty() ? str("project") : key;
                modes.push_back({id, id, title});
            }
            ui.sample_mode   = combo(content, "ArtboardSampleMode", std::move(modes));
            ui.configuration = add<TextArea>(content, {.height = 140, .padding = 12});
            style(*ui.configuration);
            take(ui.configuration->set_automation_id("ArtboardSample"));
            auto *hint = label(content, "比例只模拟图片像素密度；不代表实际显示器DPI。场景不连接业务服务。",
                               colors.secondary_text);
            hint->set_wrap(true);
            take(links.add(ui.selector->selection_changed.connect(
                [this](const auto &)
                {
                    auto &ui    = *artboards;
                    auto  valid = store_artboard_settings();
                    if (!valid)
                    {
                        note(valid.error().message);
                        const auto key = std::to_string(ui.editing_index);
                        take(ui.selector->set_selection({
                            {key, key}
                        }));
                        return;
                    }
                    ui.editing_index = std::stoul(choice(*ui.selector));
                    load_artboard_settings();
                })));
            take(links.add(ui.settings->submit_requested.connect(
                [this](u64 request)
                {
                    auto &ui = *artboards;
                    if (window.has_text_composition())
                    {
                        take(ui.settings->complete(request, "请先完成输入法输入"));
                        return;
                    }
                    auto valid = store_artboard_settings();
                    if (valid)
                    {
                        valid = validate_artboards(ui.editing);
                    }
                    if (!valid)
                    {
                        take(ui.settings->complete(request, valid.error().message));
                        return;
                    }
                    ui.specs    = ui.editing;
                    ui.selected = ui.editing_index;
                    take(ui.settings->complete(request, ""));
                    refresh_artboards(true);
                })));
        }
        ui.editing       = ui.specs;
        ui.editing_index = std::min(ui.selected, ui.specs.size() - 1);
        LookupSpec options;
        for (size_t i = 0; i < ui.specs.size(); ++i)
        {
            const auto key = std::to_string(i);
            options.entries.push_back({key, key, ui.specs[i].name});
        }
        take(ui.selector->set_options(std::move(options)));
        const auto key = std::to_string(ui.editing_index);
        take(ui.selector->set_selection({
            {key, key}
        }));
        load_artboard_settings();
        take(ui.settings->open_from(*popup_anchor));
    }
} // namespace StudioProject
