#include "view/dialogs/hsv_dialog/hsv_to_rgb.h"

#include <algorithm>

#include <cmath>

#include <cstdlib>

#include <tuple>

#include <QColor>

#include <catch2/catch_test_macros.hpp>

namespace
{
/// 用 Qt 的 QColor::fromHsv 作为独立参考(0-359 / 0-255)
QRgb qt_reference(double h, double s, double v)
{
    const int hq = static_cast<int>(h) % 360;
    const int sq = static_cast<int>(std::lround(s / 100.0 * 255.0));
    const int vq = static_cast<int>(std::lround(v / 100.0 * 255.0));
    return QColor::fromHsv(hq, sq, vq).rgb();
}

void check_close(const hsv_t& in)
{
    const rgb_t got = hsv_to_rgb(in);
    const QRgb ref  = qt_reference(in.h, in.s, in.v);
    INFO("h=" << in.h << " s=" << in.s << " v=" << in.v << " got=(" << int(got.r) << ","
              << int(got.g) << "," << int(got.b) << ")"
              << " ref=(" << qRed(ref) << "," << qGreen(ref) << "," << qBlue(ref) << ")");
    // 舍入路径不同(QColor 内部整数换算), 允许 ±1
    CHECK(std::abs(int(got.r) - qRed(ref)) <= 1);
    CHECK(std::abs(int(got.g) - qGreen(ref)) <= 1);
    CHECK(std::abs(int(got.b) - qBlue(ref)) <= 1);
}
} // namespace

TEST_CASE("hsv_to_rgb: 六个主色与黑白灰", "[view][hsv]")
{
    const auto rgb = [](hsv_t hsv) {
        const rgb_t c = hsv_to_rgb(hsv);
        return std::make_tuple(int(c.r), int(c.g), int(c.b));
    };

    CHECK(rgb({0.0, 100.0, 100.0}) == std::make_tuple(255, 0, 0));     // 红
    CHECK(rgb({60.0, 100.0, 100.0}) == std::make_tuple(255, 255, 0));  // 黄
    CHECK(rgb({120.0, 100.0, 100.0}) == std::make_tuple(0, 255, 0));   // 绿
    CHECK(rgb({180.0, 100.0, 100.0}) == std::make_tuple(0, 255, 255)); // 青
    CHECK(rgb({240.0, 100.0, 100.0}) == std::make_tuple(0, 0, 255));   // 蓝
    CHECK(rgb({300.0, 100.0, 100.0}) == std::make_tuple(255, 0, 255)); // 品红

    CHECK(rgb({0.0, 0.0, 100.0}) == std::make_tuple(255, 255, 255));  // 白
    CHECK(rgb({0.0, 0.0, 0.0}) == std::make_tuple(0, 0, 0));          // 黑
    CHECK(rgb({210.0, 0.0, 50.0}) == std::make_tuple(128, 128, 128)); // 灰
}

TEST_CASE("hsv_to_rgb: 通道不会溢出回绕(回归)", "[view][hsv]")
{
    // 纯色通道必须恰好是 255: 旧实现 lround(255.5) = 256 → uint8_t 回绕成 0,
    // 导致色环上大段颜色变黑、取色结果完全错误。
    for (int h = 0; h < 360; h += 5) {
        const rgb_t c = hsv_to_rgb({static_cast<double>(h), 100.0, 100.0});
        INFO("h=" << h << " rgb=(" << int(c.r) << "," << int(c.g) << "," << int(c.b) << ")");
        CHECK(std::max({int(c.r), int(c.g), int(c.b)}) == 255); // 至少一个通道满值
    }

    // 全零必须是纯黑(旧实现会得到 (1,1,1))
    const rgb_t black = hsv_to_rgb({123.0, 66.0, 0.0});
    CHECK(black.r == 0);
    CHECK(black.g == 0);
    CHECK(black.b == 0);

    // 超出范围的输入被钳制而不是回绕
    const rgb_t over = hsv_to_rgb({0.0, 100.0, 100.0});
    CHECK(over.r == 255);
}

TEST_CASE("hsv_to_rgb: 与 Qt 参考实现逐点一致", "[view][hsv]")
{
    for (int h = 0; h < 360; h += 7) {
        for (double s = 0.0; s <= 100.0; s += 12.5) {
            for (double v = 0.0; v <= 100.0; v += 12.5) {
                check_close({static_cast<double>(h), s, v});
            }
        }
    }
}

TEST_CASE("rgb_to_hsv: 与 Qt 参考实现一致并可在误差内往返", "[view][hsv]")
{
    for (int r = 0; r <= 255; r += 17) {
        for (int g = 0; g <= 255; g += 17) {
            for (int b = 0; b <= 255; b += 17) {
                const rgb_t in{static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                               static_cast<uint8_t>(b)};
                const hsv_t hsv = rgb_to_hsv(in);

                const QColor ref(r, g, b);
                INFO("rgb=(" << r << "," << g << "," << b << ") hsv=(" << hsv.h << "," << hsv.s
                             << "," << hsv.v << ")");
                // 饱和度/明度 0-100 与参考一致(±0.5)
                CHECK(std::abs(hsv.s - ref.hsvSaturationF() * 100.0) < 0.5);
                CHECK(std::abs(hsv.v - ref.valueF() * 100.0) < 0.5);
                // 有彩色才比较色相(灰/黑没有确定色相)
                if (hsv.s > 0.5 && hsv.v > 0.5) {
                    double diff = std::abs(hsv.h - ref.hsvHueF() * 360.0);
                    diff        = std::min(diff, 360.0 - diff);
                    CHECK(diff < 1.0);
                }

                // 往返: 同一颜色回到自身(±1)
                const rgb_t back = hsv_to_rgb(hsv);
                CHECK(std::abs(int(back.r) - r) <= 1);
                CHECK(std::abs(int(back.g) - g) <= 1);
                CHECK(std::abs(int(back.b) - b) <= 1);
            }
        }
    }
}
