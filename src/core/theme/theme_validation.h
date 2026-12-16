#pragma once

#include "plugin/theme/theme_palette.h"

#include <QString>

namespace wusic::theme
{
/// 校验并补全主题插件返回的调色板: 非法颜色/尺寸回退到按 is_dark 选择的内置默认值,
/// 并对不合法项写 warn 日志。返回的副本不依赖插件生命周期。
[[nodiscard]] ThemePalette sanitize_palette(const ThemePalette& palette, const QString& theme_name);
} // namespace wusic::theme
