#pragma once
#include <libsimple/core/event/connection_group.hpp>
#include "frame.hpp"
#include "widgets.hpp"

namespace StudioUi
{
    class FrameTimeline;

    class FramePanel
    {
    public:
        FramePanel(Container &details, const FluentPalette &colors, std::function<void(size_t)> select);
        void   hide();
        void   step(int direction);
        size_t load(const FrameTraceSnapshot &sample, const InputTraceSnapshot *input);
        void   show(const FrameTraceSnapshot &sample, const InspectionTree &tree, size_t index,
                    const InputTraceSnapshot *input);

    private:
        FluentPalette            colors;
        Container               *panel {}, *overview {}, *navigation {}, *body {};
        FrameTimeline           *timeline {};
        StudioLayout::FrameStats stats;
        Button                  *previous {}, *slowest {}, *next {};
        size_t                   peak {};
        ConnectionGroup          links;
    };
} // namespace StudioUi
