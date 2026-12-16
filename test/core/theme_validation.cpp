#include "core/theme/theme_validation.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/builtin/wusic_light_palette.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("theme validation: 非法颜色与尺寸回退到内置默认值", "[theme]")
{
    ThemePalette broken;
    broken.is_dark              = true;
    broken.window               = QColor();
    broken.button_radius        = 0;
    broken.scroll_bar_width     = -3;

    const ThemePalette fixed    = wusic::theme::sanitize_palette(broken, QStringLiteral("Broken"));
    const ThemePalette fallback = dark_palette();

    CHECK(fixed.window == fallback.window);
    CHECK(fixed.text == fallback.text);
    CHECK(fixed.item_hover == fallback.item_hover);
    CHECK(fixed.button_radius == fallback.button_radius);
    CHECK(fixed.scroll_bar_width == fallback.scroll_bar_width);
    CHECK(fixed.is_dark);
    CHECK(fixed.schema_version == kWusicThemeSchemaVersion);
}

TEST_CASE("theme validation: 亮色主题缺失颜色回退到亮色内置调色板", "[theme]")
{
    ThemePalette broken;
    broken.is_dark = false;

    const ThemePalette fixed =
        wusic::theme::sanitize_palette(broken, QStringLiteral("BrokenLight"));
    CHECK(fixed.window == light_palette().window);
    CHECK(fixed.frame_border == light_palette().frame_border);
}

TEST_CASE("theme validation: 完整合法调色板保持不变", "[theme]")
{
    ThemePalette custom      = dark_palette();
    custom.window            = QColor("#123456");
    custom.button_radius     = 9;

    const ThemePalette fixed = wusic::theme::sanitize_palette(custom, QStringLiteral("Custom"));
    CHECK(fixed.window == QColor("#123456"));
    CHECK(fixed.button_radius == 9);
    CHECK(fixed.schema_version == kWusicThemeSchemaVersion);
}

TEST_CASE("theme validation: 非法 schema_version 归一到当前版本", "[theme]")
{
    ThemePalette palette     = dark_palette();
    palette.schema_version   = 0;

    const ThemePalette fixed = wusic::theme::sanitize_palette(palette, QStringLiteral("Old"));
    CHECK(fixed.schema_version == kWusicThemeSchemaVersion);
}
