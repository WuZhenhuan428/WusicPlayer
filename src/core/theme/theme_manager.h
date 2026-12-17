#pragma once

#include "core/config_manager/i_configurable.h"
#include "core/theme/theme_types.h"

#include <QHash>
#include <QObject>
#include <QVector>

#include <functional>
#include <optional>

class QStyle;
class PluginManager;
class IThemePlugin;

/// 主题管理器——单例，负责主题发现、切换和持久化。
/// 支持三种来源：QStyleFactory 样式键（含 QStylePlugin）、内建主题插件、外部主题插件。
class ThemeManager : public QObject, public IConfigurable
{
    Q_OBJECT
public:
    static ThemeManager& instance();

    // ---- 扫描外部主题插件 ----
    void scan_external_plugins(const QString& dir);

    /// 注入 PluginManager(组合根调用): 内建/外部主题插件统一由 PluginManager 登记,
    /// 本管理器只负责查询与应用。
    void set_plugin_manager(PluginManager* plugin_manager);

    /// 所有可选主题的统一列表(顺序: Qt 样式 → 内建主题 → 外部主题插件)
    [[nodiscard]] QVector<ThemeEntry> themes() const;

    /// 测试注入: 替换 `apply_spec()` 中真正设置 QStyle/QPalette 的步骤;
    /// 返回 true 表示应用成功, 由 ThemeManager 继续更新当前主题并广播信号。传空恢复默认实现。
    using ThemeApplier = std::function<bool(const ThemeSpec&)>;
    void set_theme_applier(ThemeApplier applier);

    /// 仅供测试: 清空缓存与配置选择并恢复默认运行状态, 避免单例状态跨用例污染
    void reset_for_tests();

    /// 应用主题: 按 kind + id 统一分派; 成功返回 true 并更新当前主题
    bool apply_theme(ThemeKind kind, const QString& id);

    /// 解析配置中保存的主题选择; 不可用时回退内建主题, 无内建主题时返回 nullopt。
    /// 只做解析不应用, 供测试与调用方预判结果。
    [[nodiscard]] std::optional<ThemeEntry> resolve_stored_theme() const;

    /// 在组合根完成内建主题与插件注册后调用: 应用配置保存的主题, 失效时回退内建主题
    bool apply_stored_theme();

    // ---- 运行状态 ----
    [[nodiscard]] const ThemeEntry& current_entry() const
    {
        return current_entry_;
    }
    [[nodiscard]] QString current_theme_name() const
    {
        return current_entry_.name;
    }
    [[nodiscard]] const ThemePalette* current_palette() const;
    [[nodiscard]] QStyle* current_style() const
    {
        return current_style_;
    }

    // ---- 图标模式（独立于主题的明/暗选择） ----
    enum class IconMode
    {
        IconAuto,
        IconLight,
        IconDark,
    };
    [[nodiscard]] IconMode icon_mode() const
    {
        return icon_mode_;
    }
    void set_icon_mode(IconMode mode);
    [[nodiscard]] bool effective_icon_is_dark() const; // 根据当前主题+图标模式计算实际图标明暗

    // ---- IConfigurable ----
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override
    {
        return QStringLiteral("theme");
    }

signals:
    void sgn_theme_changed();
    void sgn_icon_mode_changed();

private:
    struct StoredSelection
    {
        bool has_section = false;
        bool valid       = false;
        ThemeKind kind   = ThemeKind::Builtin;
        QString id;
    };

    struct PluginThemeSample
    {
        const IThemePlugin* plugin = nullptr;
        ThemeEntry entry;
        ThemePalette palette;
    };

    ThemeManager();

    [[nodiscard]] bool qt_style_is_dark_cached(const QString& key) const;
    [[nodiscard]] PluginThemeSample sample_plugin_theme(ThemeKind kind, IThemePlugin* plugin) const;
    [[nodiscard]] std::optional<ThemeSpec> build_spec(ThemeKind kind, const QString& id) const;
    [[nodiscard]] std::optional<ThemeSpec> build_fallback_spec() const;
    [[nodiscard]] QVector<ThemeSpec> resolve_stored_specs() const;
    bool apply_spec(const ThemeSpec& spec);
    void invalidate_plugin_caches() const;

    // 非拥有: 组合根注入的 PluginManager(主题插件统一登记处)
    PluginManager* plugin_manager_ = nullptr;
    ThemeApplier theme_applier_; // 仅测试注入; 为空时走 QApplication 默认实现

    // 缓存: 避免每次扫描/解析都重复创建 QStyle 或调用插件的 create_palette()
    mutable QHash<QString, bool> qt_style_dark_cache_;
    mutable QHash<QString, PluginThemeSample> plugin_theme_cache_;
    mutable std::optional<QVector<ThemeSpec>> stored_plan_cache_;

    ThemeEntry current_entry_{
        ThemeKind::QtStyle,
        QStringLiteral("Fusion"),
        QStringLiteral("Fusion"),
        QStringLiteral("Qt"),
        false,
    };
    std::optional<ThemePalette> current_palette_;
    QStyle* current_style_ = nullptr;            // QApplication 拥有所有权（setStyle 后）
    IconMode icon_mode_    = IconMode::IconAuto; // 默认跟随主题
    StoredSelection stored_selection_;           // 配置中保存的选择; 由组合根就绪后应用
};
