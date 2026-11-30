#pragma once

#include <cstdint>

using hsv_t = struct HSV
{
    double h = 0.0;
    double s = 0.0;
    double v = 0.0;
};

using rgb_t = struct RGB
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};
