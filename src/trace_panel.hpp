#pragma once
#include "layout.hpp"
#include "widgets.hpp"
#include <libsimple/core/event/connection_group.hpp>
#include <unordered_map>

namespace StudioUi
{
    class TracePanel
    {
    public:
        TracePanel(Container &details, const FluentPalette &palette, bool verbose);
        void hide();
        void message(str title, str summary);
        void layout(const LayoutTrace &sample, const InspectionTree &tree);
        void input(InputTraceSnapshot sample, const InspectionTree &tree, NodeId selected);
        void step(int direction);

    private:
        void   begin(const InspectionTree &tree, str caption, str summary);
        void   select(size_t index);
        void   arrangement(size_t index);
        void   delivery(const InputTraceRecord &record);
        str    node(NodeId id) const;
        size_t count() const;

        Container                            &details;
        FluentPalette                         colors;
        bool                                  verbose;
        Container                            *panel, *overview, *navigation, *list, *body;
        TextBlock                            *position;
        Button                               *previous, *next;
        std::array<Button *, 5>               rows;
        ConnectionGroup                       links;
        size_t                                selected {}, first {};
        std::unordered_map<NodeId, str>       names;
        LayoutTrace                           trace;
        InputTraceSnapshot                    snapshot;
        std::vector<const InputTraceRecord *> deliveries;
    };
} // namespace StudioUi
