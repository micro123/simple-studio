#include <cmath>
#include "preview_host.hpp"
#include <libsimple/native_gui/numeric.hpp>
#include <libsimple/native_gui/ui_reflection.hpp>
#include <libsimple/reflection/refl/type.hpp>

namespace
{
    using namespace Simple;
    using namespace Simple::NativeGui;

    // Keep Slider's input, accessibility and range model, draw the project's scale.
    class LevelStrip final: public Slider
    {
        void on_draw(DrawContext &draw) override
        {
            const auto size   = arranged_size();
            const auto domain = range();
            const auto ratio  = (preview_value() - domain.minimum) / (domain.maximum - domain.minimum);
            const auto step   = size.x / 24;
            for (int i = 0; i < 24; ++i)
            {
                const auto  h   = (size.y - 12) * (.3f + .7f * i / 23);
                const Color ink = i + .5 <= 24 * ratio ? Color {.05f, .51f, .47f, 1} : Color {.83f, .88f, .90f, 1};
                draw.rounded_rect({i * step + 2, size.y - 6 - h, std::max(0.f, step - 4), h}, ink, 3);
            }
        }

        double pointer_value(Point position, Point, double, bool) const override
        {
            const auto domain = range();
            return std::lerp(domain.minimum, domain.maximum,
                             std::clamp(double(position.x) / std::max(1.f, arranged_size().x), 0., 1.));
        }
    };

    Status configure(StudioPreview::Page)
    {
        TypeRegistrationBatch batch {
            TypeDB::instance(),
            {"studio-example", "level-strip", true}
        };
        auto type = TypeBuilder::new_detached<LevelStrip>("LevelStrip", batch.context());
        type.add_base_type(get_type_id<Slider>(), BaseCvt(LevelStrip, Slider));
        add_ui_factory<LevelStrip>(type);
        auto definition = type.finish();
        if (!definition)
        {
            return std::unexpected(definition.error());
        }
        if (auto staged = batch.stage({get_type_id<LevelStrip>(), *definition}); !staged)
        {
            return staged;
        }
        auto committed = batch.commit();
        return committed ? Status {} : std::unexpected(committed.error().error);
    }
} // namespace

int main(int argc, char **argv)
{
    return StudioPreview::run(argc, argv, {.configure = configure, .native_runtime = true});
}
