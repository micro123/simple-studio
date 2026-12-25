#pragma once
#include "widgets.hpp"

namespace StudioUi
{
    // Zero denotes a flexible text column. All other columns have the same
    // width in the header and each data row, independent of cell content.
    inline Container &row(Container &parent, std::initializer_list<float> columns, float height = 25)
    {
        auto                  *line = add<Container>(parent, {.height = height, .gap = 6}, Flow::Grid);
        std::vector<GridTrack> tracks;
        for (auto width : columns)
        {
            tracks.push_back(width ? GridTrack::pixels(width) : GridTrack::star());
        }
        take(line->set_grid_columns(std::move(tracks)));
        take(line->set_grid_rows({GridTrack::star()}));
        return *line;
    }

    inline void cell(Container &line, str text, Color ink, Alignment align = Alignment::Start, float size = 14,
                     int weight = 400)
    {
        auto *value = label(line, std::move(text), ink, size, weight,
                            {.horizontal_alignment = align, .vertical_alignment = Alignment::Center});
        value->set_scroll_on_overflow(true);
    }

} // namespace StudioUi
