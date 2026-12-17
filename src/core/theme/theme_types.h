#pragma once

#include "plugin/theme/theme_palette.h"

#include <QString>

namespace wusic
{
/// Qt QStylePlugin 约定的插件目录名(位于 libraryPath 之下); Wusic 插件扫描需排除该目录
inline constexpr char kQtStylePluginDirName[] = "styles";
} // namespace wusic

/// 主题来源类型: 区分内建主题、外部纯数据主题插件与 QStyleFactory 样式键。
enum class ThemeKind
{
    Builtin,          // 内建主题(随程序编译的调色板插件)
    WusicThemePlugin, // 外部主题插件(IThemePlugin, 纯数据描述)
    QtStyle,          // QStyleFactory 样式键(Qt 内置样式或 QStylePlugin)
};

/// 主题列表中的一条可选项; 纯数据, 可脱离插件生命周期保存。
struct ThemeEntry
{
    ThemeKind kind = ThemeKind::QtStyle;
    QString id;   // 内建/主题插件: 插件 id; QtStyle: 样式键
    QString name; // 展示名
    QString author;
    bool is_dark = false;
};

/// 应用主题时的样式来源方式。
enum class ThemeStyleMode
{
    QStyleFactoryKey, // 直接使用 QStyleFactory::create(key), 不包装
    WusicProxy,       // WusicProxyStyle + ThemePalette
};

struct ThemeStyleSpec
{
    ThemeStyleMode mode = ThemeStyleMode::WusicProxy;
    QString style_key;    // QStyleFactoryKey 使用
    ThemePalette palette; // WusicProxy 使用
};

/// 主题应用描述: 由 ThemeManager 按统一路径应用。
struct ThemeSpec
{
    ThemeEntry entry;
    ThemeStyleSpec style;
};
