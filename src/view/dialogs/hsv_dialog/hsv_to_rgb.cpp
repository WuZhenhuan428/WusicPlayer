#include "hsv_to_rgb.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace
{
template <typename N, typename... Args>
constexpr auto max_of_all(N first, Args... rest)
{
    using common_t  = std::common_type_t<N, Args...>;
    common_t result = static_cast<common_t>(first);
    ((result = result < static_cast<common_t>(rest) ? static_cast<common_t>(rest) : result), ...);
    return result;
}

template <typename N, typename... Args>
constexpr auto min_of_all(N first, Args... rest)
{
    using common_t  = std::common_type_t<N, Args...>;
    common_t result = static_cast<common_t>(first);
    ((result = result > static_cast<common_t>(rest) ? static_cast<common_t>(rest) : result), ...);
    return result;
}
} // namespace

// hsv: 360, 100, 100
hsv_t rgb_to_hsv(rgb_t rgb)
{
    hsv_t hsv    = {};

    double r     = rgb.r / 255.0;
    double g     = rgb.g / 255.0;
    double b     = rgb.b / 255.0;
    double max   = max_of_all(r, g, b);
    double min   = min_of_all(r, g, b);

    hsv.v        = max * 100.0;
    double delta = max - min;

    if (max > 0) {
        hsv.s = (delta / max) * 100.0;
    } else {
        hsv.s = 0;
    }

    if (delta < __FLT_EPSILON__) {
        hsv.h = 0; // 灰色，色相未定义，通常设为0
    } else {
        if (max == r) {
            hsv.h = 60.0 * fmod((g - b) / delta, 6.0);
        } else if (max == g) {
            hsv.h = 60.0 * (((b - r) / delta) + 2.0);
        } else {
            hsv.h = 60.0 * (((r - g) / delta) + 4.0);
        }

        if (hsv.h < 0) {
            hsv.h += 360.0;
        }
    }

    return hsv;
}

rgb_t hsv_to_rgb(hsv_t hsv)
{
    rgb_t rgb = {0, 0, 0};

    double r  = 0;
    double g  = 0;
    double b  = 0;
    double h  = 0;
    double s  = 0;
    double v  = 0;
    double f  = 0;
    double p  = 0;
    double q  = 0;
    double t  = 0;
    int hi    = 0;

    // normalize
    h         = hsv.h / 360.0;
    s         = hsv.s / 100.0;
    v         = hsv.v / 100.0;

    // boundary
    if (s <= 0.0f) {
        r = g = b = v;
    } else {
        hi = static_cast<int>(h * 6) % 6;
        f  = (h * 6) - hi;
        p  = v * (1 - s);
        q  = v * (1 - (f * s));
        t  = v * (1 - ((1 - f) * s));

        switch (hi) {
        case 0:
            r = v;
            g = t;
            b = p;
            break;
        case 1:
            r = q;
            g = v;
            b = p;
            break;
        case 2:
            r = p;
            g = v;
            b = t;
            break;
        case 3:
            r = p;
            g = q;
            b = v;
            break;
        case 4:
            r = t;
            g = p;
            b = v;
            break;
        case 5:
            r = v;
            g = p;
            b = q;
            break;
        default:
            break;
        }
    }

    // 注意: 只需一次"四舍五入到最近的整数", 不能再额外 +0.5 ——
    // lround(255.5) == 256 溢出到 uint8_t 会回绕成 0(纯色变成黑色),
    // 而 lround(0.5) == 1 又会让 0 变成 1(黑色不够黑)。
    auto to_channel = [](double value) {
        const double clamped = std::clamp(value, 0.0, 1.0);
        return static_cast<uint8_t>(std::lround(clamped * 255.0));
    };

    rgb.r = to_channel(r);
    rgb.g = to_channel(g);
    rgb.b = to_channel(b);

    return rgb;
}
