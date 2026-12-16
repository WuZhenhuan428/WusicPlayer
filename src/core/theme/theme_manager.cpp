#include "core/theme/theme_manager.h"

#include "wusic_proxy_style.h"

#include <QApplication>
#include <QCoreApplication>
#include <QJsonObject>
#include <QStyle>
#include <QStyleFactory>

#include "core/logger/logger_manager.h"
#include "core/plugin_manager/plugin_manager.h"
#include "core/theme/theme_validation.h"
#include "plugin/i_theme_plugin.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("theme", {"console", "gui"});

/// Qt 样式没有明暗元信息, 用 standardPalette 的窗口底色亮度做启发式判断。
/// 仅在真实 QApplication 下创建 QStyle(测试使用的 QCoreApplication 不能创建控件样式)。
bool qt_style_is_dark(const QString& key)
{
    if (qobject_cast<QApplication*>(QCoreApplication::instance()) == nullptr) {
        return false;
    }
    QStyle* style = QStyleFactory::create(key);
    if (style == nullptr) {
        return false;
    }
    const QColor window = style->standardPalette().color(QPalette::Window);
    delete style;
    return window.lightness() < 128;
}

ThemeEntry make_plugin_entry(ThemeKind kind, IThemePlugin* plugin)
{
    const ThemePalette palette = plugin->create_palette();
    ThemeEntry entry;
    entry.kind    = kind;
    entry.id      = plugin->id();
    entry.name    = plugin->name();
    entry.author  = plugin->author();
    entry.is_dark = palette.is_dark;
    return entry;
}

IThemePlugin* find_plugin(PluginManager* manager, ThemeKind kind, const QString& id)
{
    if (manager == nullptr) {
        return nullptr;
    }
    QVector<IThemePlugin*> plugins;
    if (kind == ThemeKind::Builtin) {
        plugins = manager->builtin_plugins<IThemePlugin>();
    } else if (kind == ThemeKind::WusicThemePlugin) {
        plugins = manager->external_plugins<IThemePlugin>();
    }
    for (IThemePlugin* plugin : plugins) {
        if (plugin != nullptr && plugin->id() == id) {
            return plugin;
        }
    }
    return nullptr;
}
} // namespace

// ============================================================================
// 单例
// ============================================================================
ThemeManager& ThemeManager::instance()
{
    static ThemeManager inst;
    return inst;
}

ThemeManager::ThemeManager() : QObject(nullptr) {}

// ============================================================================
// 扫描外部主题插件
// ============================================================================

void ThemeManager::set_plugin_manager(PluginManager* plugin_manager)
{
    plugin_manager_ = plugin_manager;
}

void ThemeManager::scan_external_plugins(const QString& dir)
{
    // 外部主题插件统一由 PluginManager 扫描/加载, 本管理器仅查询
    if (!plugin_manager_) {
        logger->warn("[ThemeManager] plugin manager not injected, skip scan: {}", dir);
        return;
    }
    plugin_manager_->scan_directory(dir);
}

// ============================================================================
// 查询可用主题列表
// ============================================================================

QVector<ThemeEntry> ThemeManager::themes() const
{
    QVector<ThemeEntry> entries;

    for (const QString& key : QStyleFactory::keys()) {
        ThemeEntry entry;
        entry.kind    = ThemeKind::QtStyle;
        entry.id      = key;
        entry.name    = key;
        entry.author  = QStringLiteral("Qt");
        entry.is_dark = qt_style_is_dark(key);
        entries.push_back(entry);
    }

    if (plugin_manager_ == nullptr) {
        return entries;
    }
    for (IThemePlugin* plugin : plugin_manager_->builtin_plugins<IThemePlugin>()) {
        if (plugin != nullptr) {
            entries.push_back(make_plugin_entry(ThemeKind::Builtin, plugin));
        }
    }
    for (IThemePlugin* plugin : plugin_manager_->external_plugins<IThemePlugin>()) {
        if (plugin != nullptr) {
            entries.push_back(make_plugin_entry(ThemeKind::WusicThemePlugin, plugin));
        }
    }
    return entries;
}

// ============================================================================
// 应用主题
// ============================================================================

std::optional<ThemeSpec> ThemeManager::build_spec(ThemeKind kind, const QString& id) const
{
    if (id.isEmpty()) {
        return std::nullopt;
    }

    ThemeSpec spec;
    spec.entry.kind = kind;
    spec.entry.id   = id;

    if (kind == ThemeKind::QtStyle) {
        if (!QStyleFactory::keys().contains(id)) {
            logger->warn("[ThemeManager] Qt style '{}' not found", id);
            return std::nullopt;
        }
        spec.entry.name      = id;
        spec.entry.author    = QStringLiteral("Qt");
        spec.style.mode      = ThemeStyleMode::QStyleFactoryKey;
        spec.style.style_key = id;
        return spec;
    }

    IThemePlugin* plugin = find_plugin(plugin_manager_, kind, id);
    if (plugin == nullptr) {
        logger->warn("[ThemeManager] theme '{}' not found (kind={})", id,
                     kind == ThemeKind::Builtin ? "builtin" : "external");
        return std::nullopt;
    }

    spec.entry.name    = plugin->name();
    spec.entry.author  = plugin->author();
    spec.style.mode    = ThemeStyleMode::WusicProxy;
    // 数据在应用前复制并校验, 此后不再引用插件对象/代码; 插件卸载后已应用样式仍有效
    spec.style.palette = wusic::theme::sanitize_palette(plugin->create_palette(), spec.entry.name);
    spec.entry.is_dark = spec.style.palette.is_dark;
    return spec;
}

bool ThemeManager::apply_theme(ThemeKind kind, const QString& id)
{
    const auto spec = build_spec(kind, id);
    if (!spec) {
        return false;
    }
    if (qApp == nullptr) {
        logger->warn("[ThemeManager] QApplication not ready, skip applying theme '{}'", id);
        return false;
    }

    QStyle* style = nullptr;
    switch (spec->style.mode) {
    case ThemeStyleMode::QStyleFactoryKey:
        style = QStyleFactory::create(spec->style.style_key);
        if (style == nullptr) {
            logger->warn("[ThemeManager] failed to create Qt style '{}'", spec->style.style_key);
            return false;
        }
        break;
    case ThemeStyleMode::WusicProxy:
        // 基础样式固定为 Fusion, 主题插件只能通过 ThemePalette 参数影响绘制
        style = new WusicProxyStyle(spec->style.palette, QStringLiteral("Fusion"));
        break;
    }

    qApp->setStyle(style); // qApp 接管所有权
    qApp->setPalette(style->standardPalette());

    current_entry_ = spec->entry;
    if (spec->style.mode == ThemeStyleMode::WusicProxy) {
        current_palette_ = spec->style.palette;
    } else {
        current_palette_.reset();
    }
    current_style_ = qApp->style();
    emit sgn_theme_changed();
    return true;
}

// ============================================================================
// 运行状态
// ============================================================================

const ThemePalette* ThemeManager::current_palette() const
{
    return current_palette_ ? &*current_palette_ : nullptr;
}

void ThemeManager::set_icon_mode(IconMode mode)
{
    icon_mode_ = mode;
    // 图标切换后通知 UI 刷新（WControlBar 会通过 iconPath 读取）
    emit sgn_theme_changed();
}

bool ThemeManager::effective_icon_is_dark() const
{
    switch (icon_mode_) {
    case IconMode::IconDark:
        return true;
    case IconMode::IconLight:
        return false;
    case IconMode::IconAuto:
    default:
        return current_entry_.is_dark;
    }
}

// ============================================================================
// IConfigurable —— 持久化
// ============================================================================

void ThemeManager::load_from_json(const QJsonObject& json)
{
    const QJsonObject sub  = json.value(config_sub_key()).toObject();
    const QString source   = sub.value("source").toString(QStringLiteral("system"));
    const QString name     = sub.value("name").toString(QStringLiteral("Fusion"));

    // 图标模式
    const QString icon_str = sub.value("icon_mode").toString(QStringLiteral("auto"));
    if (icon_str == QStringLiteral("light")) {
        icon_mode_ = IconMode::IconLight;
    } else if (icon_str == QStringLiteral("dark")) {
        icon_mode_ = IconMode::IconDark;
    } else {
        icon_mode_ = IconMode::IconAuto;
    }

    ThemeKind kind = ThemeKind::QtStyle;
    if (source == QStringLiteral("builtin")) {
        kind = ThemeKind::Builtin;
    } else if (source == QStringLiteral("external")) {
        kind = ThemeKind::WusicThemePlugin;
    }

    QString id = name;
    if (kind != ThemeKind::QtStyle) {
        id.clear();
        for (const ThemeEntry& entry : themes()) {
            if (entry.kind == kind && entry.name == name) {
                id = entry.id;
                break;
            }
        }
    }
    if (id.isEmpty()) {
        logger->warn("[ThemeManager] saved theme '{}' is not available", name);
        return;
    }
    if (!apply_theme(kind, id)) {
        logger->warn("[ThemeManager] failed to restore theme '{}'", name);
    }
}

QJsonObject ThemeManager::save_to_json()
{
    QJsonObject obj;
    switch (current_entry_.kind) {
    case ThemeKind::Builtin:
        obj["source"] = "builtin";
        break;
    case ThemeKind::WusicThemePlugin:
        obj["source"] = "external";
        break;
    case ThemeKind::QtStyle:
        obj["source"] = "system";
        break;
    }
    obj["name"] = current_entry_.name;
    switch (icon_mode_) {
    case IconMode::IconLight:
        obj["icon_mode"] = "light";
        break;
    case IconMode::IconDark:
        obj["icon_mode"] = "dark";
        break;
    default:
        obj["icon_mode"] = "auto";
        break;
    }
    return obj;
}
