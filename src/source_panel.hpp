#pragma once
#include "source.hpp"
#include "widgets.hpp"
#include <libsimple/core/event/connection_group.hpp>

namespace StudioSource
{
    using namespace StudioUi;

    class Panel
    {
        Window                  &window;
        fs::path                 project;
        std::optional<Edit>      edit;
        Button                  *locate {}, *preview {}, *undo {}, *save {};
        TextBox                 *width {};
        TextBlock               *origin {}, *change {};
        ConnectionGroup          links;
        std::function<void(str)> report;
        bool                     busy {}, navigation {};

        void note(str message)
        {
            take(change->set_text(message));
            report(std::move(message));
        }

        void draft(bool revert)
        {
            if (busy || !edit)
            {
                return;
            }
            auto status = revert ? edit->undo() : edit->preview(str(width->buffer().text()));
            if (!status)
            {
                note(status.error().message);
                return;
            }
            const bool dirty = edit->file.document()->dirty();
            take(width->set_text(dirty ? edit->after : edit->before));
            enable(false);
            note(dirty ? std::format("待确认    Width: {}  →  {} dp", edit->before, edit->after)
                       : "已撤销草稿，磁盘未改动。");
        }

    public:
        Panel(Container &parent, Window &host, fs::path root, const FluentPalette &colors,
              std::function<void(bool)> request, std::function<void(str)> notify, bool navigate)
            : window(host), project(std::move(root)), report(std::move(notify)), navigation(navigate)
        {
            auto *panel = add<Container>(parent, {
                                                     .padding = 12,
                                                     .gap     = 9,
                                                     .margin  = {0, 0, 0, 12}
            });
            take(panel->set_style({.background = colors.canvas}));
            take(panel->set_corner_radius(7));
            auto button = [&](Container &bar, str text, float w, bool primary, auto action)
            {
                auto *b = add<Button>(bar,
                                      {
                                          .width   = w,
                                          .height  = 34,
                                          .padding = {10, 4}
                },
                                      std::move(text));
                b->set_wrap(false);
                auto caption = std::make_unique<TextBlock>(b->text());
                caption->set_wrap(false);
                take(caption->set_layout(
                    {.horizontal_alignment = Alignment::Center, .vertical_alignment = Alignment::Center}));
                take(b->set_content(std::move(caption)));
                take(apply_fluent_button(*b, colors, primary));
                take(links.add(b->clicked.connect(std::move(action))));
                return b;
            };
            auto *head = add<Container>(*panel, {.height = 34, .gap = 8}, Flow::Row);
            label(*head, "项目源码", colors.text, 16, 600, {.flex = 1, .vertical_alignment = Alignment::Center});
            locate = button(*head, "定位  F4", 100, false,
                            [request]
                            {
                                request(false);
                            });
            origin = label(*panel, "", colors.secondary_text, 14);
            origin->set_scroll_on_overflow(true);
            auto *bar = add<Container>(*panel, {.height = 36, .gap = 7}, Flow::Grid);
            take(bar->set_grid_rows({GridTrack::star()}));
            take(bar->set_grid_columns({GridTrack::pixels(50), GridTrack::star(), GridTrack::pixels(66),
                                        GridTrack::pixels(66), GridTrack::pixels(92)}));
            if (navigation)
            {
                take(bar->set_visibility(Visibility::Collapsed));
            }
            label(*bar, "Width", colors.text, 14, 500, {.width = 50, .vertical_alignment = Alignment::Center});
            width = add<TextBox>(*bar, {.height = 36, .padding = 7});
            width->set_semantics("宽度 dp", Role::TextBox);
            take(width->set_style({.background = colors.surface, .border = colors.border, .border_width = 1}));
            preview = button(*bar, "预览", 66, false,
                             [this]
                             {
                                 draft(false);
                             });
            undo    = button(*bar, "撤销", 66, false,
                             [this]
                             {
                              draft(true);
                             });
            save    = button(*bar, "确认保存", 92, true,
                             [request]
                             {
                              request(true);
                             });
            change  = label(*panel, "", colors.info_text, 14, 500);
            change->set_scroll_on_overflow(true);
            auto key = [&](str name, auto action)
            {
                take(links.add(window.register_shortcut(take(KeyGesture::parse(name)), action)));
            };
            key("F4",
                [request]
                {
                    request(false);
                });
            if (navigation)
            {
                reset(nullptr);
                return;
            }
            key("Ctrl+Enter",
                [this]
                {
                    if (!busy && edit && !edit->file.document()->dirty() && !edit->saved)
                    {
                        draft(false);
                    }
                });
            key("Alt+Z",
                [this]
                {
                    if (!busy && edit && edit->file.document()->can_undo())
                    {
                        draft(true);
                    }
                });
            key("Ctrl+S",
                [request]
                {
                    request(true);
                });
            reset(nullptr);
        }

        void reset(const InspectionNode *node)
        {
            edit.reset();
            take(width->set_text(""));
            take(origin->set_text(node && !node->source.file.empty()
                                      ? std::format("{}  ·  {}:{}:{}", node->declaration.component,
                                                    Path {node->source.file}.filename(), node->source.line,
                                                    node->source.column)
                                      : "无页面声明"));
            take(change->set_text(navigation ? "按 F4 核对声明并在工作台定位。"
                                             : "选择控件后按 F4 核对项目文件与实例。"));
            enable(false);
        }

        bool pending() const
        {
            return edit && edit->file.document()->dirty();
        }

        void enable(bool locked)
        {
            busy                = locked;
            const bool editable = !locked && edit && !pending() && !edit->saved;
            take(locate->set_enabled(!locked && !pending()));
            take(width->set_enabled(editable));
            take(preview->set_enabled(editable));
            take(undo->set_enabled(!locked && edit && edit->file.document()->can_undo()));
            take(save->set_enabled(!locked && pending()));
        }

        void accept(const InspectionTree &live, const InspectionTree &original, const InspectionNode &node,
                    bool publish)
        {
            auto verified = verify(live, original.window, original.scene, node);
            if (!verified)
            {
                reset(&node);
                note("只读 · " + verified.error().message);
                return;
            }
            if (!node.declaration.dependency_digest.empty())
            {
                reset(&node);
                auto result = locate_import(project, live, node);
                if (!result)
                {
                    note("只读 · " + result.error().message);
                    return;
                }
                take(origin->set_text(result->instance));
                note("只读 · " + result->definition);
                return;
            }
            if (publish)
            {
                if (!pending())
                {
                    note("草稿已失效，未写入。");
                    return;
                }
                auto status = edit->publish(project, node);
                if (!status)
                {
                    reset(&node);
                    note(status.error().message);
                    return;
                }
                enable(false);
                note("已保存。重启目标复核，或撤销后再确认。");
                return;
            }
            auto opened = Edit::open(project, node);
            if (!opened)
            {
                reset(&node);
                note("只读 · " + opened.error().message);
                return;
            }
            edit = std::move(*opened);
            take(origin->set_text(std::format(
                "{}:{}:{}  ·  {}  #{}", edit->path.lexically_relative(project).generic_string(), node.source.line,
                node.source.column, node.declaration.component, node.declaration.instance)));
            take(width->set_text(edit->before));
            enable(false);
            window.focus(width->id());
            note("已核对 Width = " + edit->before + " dp，修改后预览差异。");
        }
    };
} // namespace StudioSource
