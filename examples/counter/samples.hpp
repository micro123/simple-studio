#pragma once
#include <array>
#include <cmath>
#include <cstdint>

inline std::array<std::int64_t, 32> samples(std::int64_t count)
{
    std::array<std::int64_t, 32> values;
    for (int i = 0; i < 32; ++i)
    {
        double x  = double(i) * .32 + double(count) * .24;
        values[i] = std::lround(58 + 38 * std::sin(x) + 14 * std::sin(2 * x));
    }
    return values;
}
