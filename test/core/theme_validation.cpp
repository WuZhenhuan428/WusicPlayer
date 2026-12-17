#include "core/theme/theme_validation.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/builtin/wusic_light_palette.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("theme validation: 非法颜色与尺寸回退到内置默认值", "[theme]")
{
    ThemePalette broken;
    broken.is_dark              = true;
    broken.window               = QColor();
    broken.button_radius        = -1;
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

TEST_CASE("theme validation: 圆角 0 是合法的直角主题取值", "[theme]")
{
    ThemePalette palette;
    palette.is_dark          = true;
    palette.button_radius    = 0;
    palette.panel_radius     = 0;
    palette.menu_radius      = 0;

    const ThemePalette fixed = wusic::theme::sanitize_palette(palette, QStringLiteral("Sharp"));
    CHECK(fixed.button_radius == 0);
    CHECK(fixed.panel_radius == 0);
    CHECK(fixed.menu_radius == 0);
}

TEST_CASE("theme validation: 非尺寸类宽度/高度 0 仍视为非法", "[theme]")
{
    ThemePalette palette;
    palette.is_dark          = true;
    palette.scroll_bar_width = 0;
    palette.slider_groove_h  = 0;
    palette.slider_handle_w  = 0;
    palette.separator_w      = 0;
    palette.tab_bar_height   = 0;

    const ThemePalette fixed = wusic::theme::sanitize_palette(palette, QStringLiteral("ZeroSize"));
    const ThemePalette fallback = dark_palette();
    CHECK(fixed.scroll_bar_width == fallback.scroll_bar_width);
    CHECK(fixed.slider_groove_h == fallback.slider_groove_h);
    CHECK(fixed.slider_handle_w == fallback.slider_handle_w);
    CHECK(fixed.separator_w == fallback.separator_w);
    CHECK(fixed.tab_bar_height == fallback.tab_bar_height);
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
