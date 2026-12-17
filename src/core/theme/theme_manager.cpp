#include "core/theme/theme_manager.h"

#include "wusic_proxy_style.h"

#include <QApplication>
#include <QCoreApplication>
#include <QJsonObject>
#include <QStyle>
#include <QStyleFactory>

#include <algorithm>
#include <utility>

#include "core/logger/logger_manager.h"
#include "core/plugin_manager/plugin_manager.h"
#include "core/theme/builtin/builtin_theme_ids.h"
#include "core/theme/theme_validation.h"
#include "plugin/i_theme_plugin.h"
namespace
{
// NOLINTNEXTLINE
Logger* logger = LoggerManager::file_logger("theme", {"console", "gui"});

/// Qt 样式没有明暗元信息, 用 standardPalette 的窗口底色亮度做启发式判断。
/// 仅在真实 QApplication 下创建 QStyle(测试使用的 QCoreApplication 不能创建控件样式)。
bool probe_qt_style_is_dark(const QString& key)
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

QString kind_to_string(ThemeKind kind)
{
    switch (kind) {
    case ThemeKind::Builtin:
        return QStringLiteral("builtin");
    case ThemeKind::WusicThemePlugin:
        return QStringLiteral("theme_plugin");
    case ThemeKind::QtStyle:
    default:
        return QStringLiteral("qt_style");
    }
}

std::optional<ThemeKind> kind_from_string(const QString& value)
{
    if (value == QStringLiteral("builtin")) {
        return ThemeKind::Builtin;
    }
    if (value == QStringLiteral("theme_plugin")) {
        return ThemeKind::WusicThemePlugin;
    }
    if (value == QStringLiteral("qt_style")) {
        return ThemeKind::QtStyle;
    }
    return std::nullopt;
}

constexpr const char* kFallbackBuiltinId = wusic::theme::builtin::kDarkThemeId;

QString plugin_cache_key(ThemeKind kind, const QString& id)
{
    return kind_to_string(kind) + QLatin1Char(':') + id;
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
    invalidate_plugin_caches();
}

void ThemeManager::scan_external_plugins(const QString& dir)
{
    // 外部主题插件统一由 PluginManager 扫描/加载, 本管理器仅查询
    if (!plugin_manager_) {
        logger->warn("[ThemeManager] plugin manager not injected, skip scan: {}", dir);
        return;
    }
    // 与启动扫描保持同一规则: Qt 样式插件目录不交给 Wusic 插件管理器
    plugin_manager_->scan_directory(dir,
                                    QStringList{QString::fromLatin1(wusic::kQtStylePluginDirName)});
    invalidate_plugin_caches();
}

void ThemeManager::invalidate_plugin_caches() const
{
    plugin_theme_cache_.clear();
    stored_plan_cache_.reset();
}

// ============================================================================
// 查询可用主题列表
// ============================================================================

bool ThemeManager::qt_style_is_dark_cached(const QString& key) const
{
    const auto it = qt_style_dark_cache_.constFind(key);
    if (it != qt_style_dark_cache_.constEnd()) {
        return it.value();
    }
    const bool dark = probe_qt_style_is_dark(key);
    qt_style_dark_cache_.insert(key, dark);
    return dark;
}

ThemeManager::PluginThemeSample ThemeManager::sample_plugin_theme(ThemeKind kind,
                                                                  IThemePlugin* plugin) const
{
    const QString key = plugin_cache_key(kind, plugin->id());
    const auto it     = plugin_theme_cache_.constFind(key);
    if (it != plugin_theme_cache_.constEnd() && it.value().plugin == plugin) {
        return it.value();
    }

    PluginThemeSample sample;
    sample.plugin       = plugin;
    sample.entry.kind   = kind;
    sample.entry.id     = plugin->id();
    sample.entry.name   = plugin->name();
    sample.entry.author = plugin->author();
    // 插件返回的数据在此复制并校验一次; 列表展示与应用共用同一份采样结果
    sample.palette = wusic::theme::sanitize_palette(plugin->create_palette(), sample.entry.name);
    sample.entry.is_dark = sample.palette.is_dark;
    plugin_theme_cache_.insert(key, sample);
    return sample;
}

QVector<ThemeEntry> ThemeManager::themes() const
{
    // 主题列表刷新可能发生在插件增删之后, 丢弃旧的存储解析结果, 下次应用时重新解析
    stored_plan_cache_.reset();

    QVector<ThemeEntry> entries;

    for (const QString& key : QStyleFactory::keys()) {
        ThemeEntry entry;
        entry.kind    = ThemeKind::QtStyle;
        entry.id      = key;
        entry.name    = key;
        entry.author  = QStringLiteral("Qt");
        entry.is_dark = qt_style_is_dark_cached(key);
        entries.push_back(entry);
    }

    if (plugin_manager_ == nullptr) {
        return entries;
    }

    QVector<ThemeEntry> builtin_entries;
    for (IThemePlugin* plugin : plugin_manager_->builtin_plugins<IThemePlugin>()) {
        if (plugin != nullptr) {
            builtin_entries.push_back(sample_plugin_theme(ThemeKind::Builtin, plugin).entry);
        }
    }
    std::ranges::sort(builtin_entries,
                      [](const ThemeEntry& a, const ThemeEntry& b) { return a.id < b.id; });

    QVector<ThemeEntry> external_entries;
    for (IThemePlugin* plugin : plugin_manager_->external_plugins<IThemePlugin>()) {
        if (plugin != nullptr) {
            external_entries.push_back(
                sample_plugin_theme(ThemeKind::WusicThemePlugin, plugin).entry);
        }
    }
    std::ranges::sort(external_entries,
                      [](const ThemeEntry& a, const ThemeEntry& b) { return a.id < b.id; });

    for (const ThemeEntry& entry : builtin_entries) {
        entries.push_back(entry);
    }
    for (const ThemeEntry& entry : external_entries) {
        entries.push_back(entry);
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
        spec.entry.is_dark   = qt_style_is_dark_cached(id);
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

    const PluginThemeSample sample = sample_plugin_theme(kind, plugin);
    spec.entry                     = sample.entry;
    spec.style.mode                = ThemeStyleMode::WusicProxy;
    spec.style.palette             = sample.palette;
    return spec;
}

bool ThemeManager::apply_theme(ThemeKind kind, const QString& id)
{
    const auto spec = build_spec(kind, id);
    if (!spec) {
        return false;
    }
    return apply_spec(*spec);
}

void ThemeManager::set_theme_applier(ThemeApplier applier)
{
    theme_applier_ = std::move(applier);
}

void ThemeManager::reset_for_tests()
{
    plugin_manager_ = nullptr;
    theme_applier_  = nullptr;
    current_entry_  = {
        ThemeKind::QtStyle,
        QStringLiteral("Fusion"),
        QStringLiteral("Fusion"),
        QStringLiteral("Qt"),
        false,
    };
    current_palette_.reset();
    current_style_    = nullptr;
    icon_mode_        = IconMode::IconAuto;
    stored_selection_ = {};
    qt_style_dark_cache_.clear();
    plugin_theme_cache_.clear();
    stored_plan_cache_.reset();
}

std::optional<ThemeSpec> ThemeManager::build_fallback_spec() const
{
    IThemePlugin* fallback = nullptr;
    if (plugin_manager_ != nullptr) {
        QVector<IThemePlugin*> builtins;
        for (IThemePlugin* plugin : plugin_manager_->builtin_plugins<IThemePlugin>()) {
            if (plugin != nullptr) {
                builtins.push_back(plugin);
            }
        }
        std::ranges::sort(builtins,
                          [](IThemePlugin* a, IThemePlugin* b) { return a->id() < b->id(); });
        for (IThemePlugin* plugin : builtins) {
            if (plugin->id() == QString::fromLatin1(kFallbackBuiltinId)) {
                fallback = plugin;
                break;
            }
        }
        if (fallback == nullptr && !builtins.isEmpty()) {
            fallback = builtins.first();
        }
    }
    if (fallback == nullptr) {
        logger->error("[ThemeManager] no built-in theme available; keeping current style");
        return std::nullopt;
    }
    return build_spec(ThemeKind::Builtin, fallback->id());
}

QVector<ThemeSpec> ThemeManager::resolve_stored_specs() const
{
    if (stored_plan_cache_.has_value()) {
        return *stored_plan_cache_;
    }

    QVector<ThemeSpec> specs;
    if (stored_selection_.valid) {
        auto spec = build_spec(stored_selection_.kind, stored_selection_.id);
        if (spec) {
            specs.push_back(*spec);
        } else {
            logger->warn(
                "[ThemeManager] saved theme '{}' is unavailable; falling back to built-in theme",
                stored_selection_.id);
        }
    } else if (stored_selection_.has_section) {
        logger->warn("[ThemeManager] theme config is invalid; falling back to built-in theme");
    }

    auto fallback = build_fallback_spec();
    if (fallback) {
        const bool same_as_first = !specs.isEmpty() &&
                                   specs.first().entry.kind == fallback->entry.kind &&
                                   specs.first().entry.id == fallback->entry.id;
        if (!same_as_first) {
            if (specs.isEmpty()) {
                logger->info("[ThemeManager] using built-in fallback theme '{}'",
                             fallback->entry.id);
            }
            specs.push_back(*fallback);
        }
    }
    stored_plan_cache_ = specs;
    return specs;
}

std::optional<ThemeEntry> ThemeManager::resolve_stored_theme() const
{
    const auto specs = resolve_stored_specs();
    if (specs.isEmpty()) {
        return std::nullopt;
    }
    return specs.first().entry;
}

bool ThemeManager::apply_stored_theme()
{
    const auto specs = resolve_stored_specs();
    if (specs.isEmpty()) {
        return false;
    }
    for (int i = 0; i < specs.size(); ++i) {
        if (apply_spec(specs.at(i))) {
            return true;
        }
        if (i + 1 < specs.size()) {
            logger->warn("[ThemeManager] failed to apply theme '{}'; trying built-in fallback '{}'",
                         specs.at(i).entry.id, specs.at(i + 1).entry.id);
        }
    }
    logger->error("[ThemeManager] failed to apply all candidate themes; keeping current style");
    return false;
}

bool ThemeManager::apply_spec(const ThemeSpec& spec)
{
    QStyle* applied_style = nullptr;
    if (theme_applier_) {
        if (!theme_applier_(spec)) {
            return false;
        }
        auto* app     = qobject_cast<QApplication*>(QCoreApplication::instance());
        applied_style = app != nullptr ? app->style() : nullptr;
    } else {
        auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
        if (app == nullptr) {
            logger->warn("[ThemeManager] QApplication not ready, skip applying theme '{}'",
                         spec.entry.name);
            return false;
        }

        QStyle* style = nullptr;
        switch (spec.style.mode) {
        case ThemeStyleMode::QStyleFactoryKey:
            style = QStyleFactory::create(spec.style.style_key);
            if (style == nullptr) {
                logger->warn("[ThemeManager] failed to create Qt style '{}'", spec.style.style_key);
                return false;
            }
            break;
        case ThemeStyleMode::WusicProxy:
            // 基础样式固定为 Fusion, 主题插件只能通过 ThemePalette 参数影响绘制
            style = new WusicProxyStyle(spec.style.palette, QStringLiteral("Fusion"));
            break;
        }

        app->setStyle(style); // QApplication 接管所有权
        app->setPalette(style->standardPalette());
        applied_style = app->style();
    }

    current_entry_ = spec.entry;
    if (spec.style.mode == ThemeStyleMode::WusicProxy) {
        current_palette_ = spec.style.palette;
    } else {
        current_palette_.reset();
    }
    current_style_ = applied_style;
    logger->info("[ThemeManager] applied theme '{}' (kind={}, id={})", spec.entry.name,
                 kind_to_string(spec.entry.kind), spec.entry.id);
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
    if (icon_mode_ == mode) {
        return;
    }
    icon_mode_ = mode;
    emit sgn_icon_mode_changed();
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
    const QJsonObject sub = json.value(config_sub_key()).toObject();

    // 这里只记录选择, 不应用主题: 此时内建主题/外部插件可能尚未注册
    stored_selection_     = {};
    stored_plan_cache_.reset();
    if (!json.value(config_sub_key()).isObject()) {
        icon_mode_ = IconMode::IconAuto;
        return;
    }
    stored_selection_.has_section = true;

    // 图标模式
    const QString icon_str        = sub.value("icon_mode").toString(QStringLiteral("auto"));
    if (icon_str == QStringLiteral("light")) {
        icon_mode_ = IconMode::IconLight;
    } else if (icon_str == QStringLiteral("dark")) {
        icon_mode_ = IconMode::IconDark;
    } else {
        icon_mode_ = IconMode::IconAuto;
    }

    const QString kind_str = sub.value("kind").toString();
    const QString id       = sub.value("id").toString();
    const auto kind        = kind_from_string(kind_str);
    if (!kind || id.isEmpty()) {
        logger->warn("[ThemeManager] invalid theme config (kind='{}', id='{}')", kind_str, id);
        return;
    }
    stored_selection_.valid = true;
    stored_selection_.kind  = *kind;
    stored_selection_.id    = id;
}

QJsonObject ThemeManager::save_to_json()
{
    QJsonObject obj;
    obj["kind"] = kind_to_string(current_entry_.kind);
    obj["id"]   = current_entry_.id;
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
