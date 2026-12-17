#include "core/theme/theme_validation.h"

#include "core/logger/logger_manager.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/builtin/wusic_light_palette.h"

#include <QColor>
#include <QStringList>

namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("theme", {"console", "gui"});
} // namespace

namespace wusic::theme
{
ThemePalette sanitize_palette(const ThemePalette& palette, const QString& theme_name)
{
    ThemePalette result = palette;

    if (result.schema_version != kWusicThemeSchemaVersion) {
        logger->warn("[ThemeManager] theme '{}' uses schema_version {} (supported {}); "
                     "unknown fields are ignored and missing values use defaults",
                     theme_name, result.schema_version, kWusicThemeSchemaVersion);
        if (result.schema_version <= 0) {
            result.schema_version = kWusicThemeSchemaVersion;
        }
    }

    const ThemePalette fallback = result.is_dark ? dark_palette() : light_palette();
    QStringList invalid_colors;
    QStringList invalid_sizes;

    auto fill_color = [&invalid_colors](const char* field, QColor& value,
                                        const QColor& default_value) {
        if (!value.isValid()) {
            value = default_value;
            invalid_colors.push_back(QString::fromLatin1(field));
        }
    };
    // 尺寸字段的合法下界不同: 圆角允许 0(直角), 宽度/高度/间距必须为正
    auto fill_size = [&invalid_sizes](const char* field, int& value, int default_value,
                                      int min_value) {
        if (value < min_value) {
            value = default_value;
            invalid_sizes.push_back(QString::fromLatin1(field));
        }
    };

    fill_color("window", result.window, fallback.window);
    fill_color("window_text", result.window_text, fallback.window_text);
    fill_color("base", result.base, fallback.base);
    fill_color("alternate_base", result.alternate_base, fallback.alternate_base);
    fill_color("text", result.text, fallback.text);
    fill_color("button", result.button, fallback.button);
    fill_color("button_text", result.button_text, fallback.button_text);
    fill_color("bright_text", result.bright_text, fallback.bright_text);
    fill_color("highlight", result.highlight, fallback.highlight);
    fill_color("highlighted_text", result.highlighted_text, fallback.highlighted_text);
    fill_color("tool_tip_base", result.tool_tip_base, fallback.tool_tip_base);
    fill_color("tool_tip_text", result.tool_tip_text, fallback.tool_tip_text);
    fill_color("sidebar_bg", result.sidebar_bg, fallback.sidebar_bg);
    fill_color("control_bar_bg", result.control_bar_bg, fallback.control_bar_bg);
    fill_color("control_bar_border", result.control_bar_border, fallback.control_bar_border);
    fill_color("menu_bar_bg", result.menu_bar_bg, fallback.menu_bar_bg);
    fill_color("splitter_handle", result.splitter_handle, fallback.splitter_handle);
    fill_color("scroll_bar_bg", result.scroll_bar_bg, fallback.scroll_bar_bg);
    fill_color("scroll_bar_handle", result.scroll_bar_handle, fallback.scroll_bar_handle);
    fill_color("progress_bar_bg", result.progress_bar_bg, fallback.progress_bar_bg);
    fill_color("progress_bar_fill", result.progress_bar_fill, fallback.progress_bar_fill);
    fill_color("item_hover", result.item_hover, fallback.item_hover);
    fill_color("item_selected", result.item_selected, fallback.item_selected);
    fill_color("frame_border", result.frame_border, fallback.frame_border);

    fill_size("button_radius", result.button_radius, fallback.button_radius, 0);
    fill_size("panel_radius", result.panel_radius, fallback.panel_radius, 0);
    fill_size("menu_radius", result.menu_radius, fallback.menu_radius, 0);
    fill_size("scroll_bar_width", result.scroll_bar_width, fallback.scroll_bar_width, 1);
    fill_size("slider_groove_h", result.slider_groove_h, fallback.slider_groove_h, 1);
    fill_size("slider_handle_w", result.slider_handle_w, fallback.slider_handle_w, 1);
    fill_size("separator_w", result.separator_w, fallback.separator_w, 1);
    fill_size("tab_bar_height", result.tab_bar_height, fallback.tab_bar_height, 1);

    if (!invalid_colors.isEmpty()) {
        logger->warn("[ThemeManager] theme '{}' has invalid/missing color(s): {}; "
                     "replaced with built-in defaults",
                     theme_name, invalid_colors.join(QStringLiteral(", ")).toStdString());
    }
    if (!invalid_sizes.isEmpty()) {
        logger->warn("[ThemeManager] theme '{}' has invalid size(s): {}; "
                     "replaced with built-in defaults",
                     theme_name, invalid_sizes.join(QStringLiteral(", ")).toStdString());
    }

    return result;
}
} // namespace wusic::theme
