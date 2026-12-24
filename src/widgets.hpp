#pragma once
#include <libsimple/native_gui/fluent.hpp>
#include <libsimple/native_gui/application.hpp>

namespace StudioUi
{
    using namespace Simple;
    using namespace Simple::NativeGui;

    template <class T>
    T take(Result<T> result)
    {
        if (!result)
        {
            throw std::runtime_error(result.error().describe());
        }
        if constexpr (!std::is_void_v<T>)
        {
            return std::move(*result);
        }
    }

    inline Status load_studio_icons(Application &app, bool fallback)
    {
        auto face = app.load_font({.path     = (Path::app_binary_dir() / "ui/StudioIcons.ttf").to_string(),
                                   .family   = "Studio Icons",
                                   .fallback = fallback});
        if (!face)
        {
            return std::unexpected(face.error());
        }
        return {};
    }

    template <class T, class... Args>
    T *add(Container &parent, Layout layout, Args &&...args)
    {
        auto  item    = std::make_unique<T>(std::forward<Args>(args)...);
        auto *control = item.get();
        take(control->set_layout(layout));
        parent.append(std::move(item));
        return control;
    }

    inline TextBlock *label(Container &parent, str value, Color ink, float size = 15, int weight = 400,
                            Layout layout = {})
    {
        auto *text = add<TextBlock>(parent, layout, std::move(value));
        take(text->set_style({.foreground = ink, .font_size = size, .font_weight = weight}));
        text->set_wrap(false);
        return text;
    }

} // namespace StudioUi
