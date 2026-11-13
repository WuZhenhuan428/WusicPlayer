#pragma once

#include <cstdint>

using hsv_t = struct HSV
{
    double h;
    double s;
    double v;
};

using rgb_t = struct RGB
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
};
