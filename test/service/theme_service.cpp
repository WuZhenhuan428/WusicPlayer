#include "service/theme_service.h"
#include "core/plugin_manager/plugin_manager.h"
#include "core/theme/builtin/builtin_theme_plugin.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/theme_manager.h"
#include "model/theme_settings_model.h"

#include <QStyleFactory>

#include <catch2/catch_test_macros.hpp>

namespace
{
class ThemePluginGuard
{
public:
    explicit ThemePluginGuard(PluginManager* manager)
    {
        ThemeManager::instance().set_plugin_manager(manager);
    }
    ~ThemePluginGuard()
    {
        ThemeManager::instance().set_plugin_manager(nullptr);
    }
    ThemePluginGuard(const ThemePluginGuard&)            = delete;
    ThemePluginGuard& operator=(const ThemePluginGuard&) = delete;
};

const ThemeEntry* find_entry(const QVector<ThemeEntry>& entries, ThemeKind kind, const QString& id)
{
    for (const ThemeEntry& entry : entries) {
        if (entry.kind == kind && entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}
} // namespace

TEST_CASE("ThemeManager: 统一主题列表按类型收集", "[theme]")
{
    PluginManager pm;
    BuiltinThemePlugin dark(QStringLiteral("wusic.theme.dark"), QStringLiteral("Wusic Dark"),
                            QStringLiteral("1.0.0"), QStringLiteral("Built-in dark theme"),
                            QStringLiteral("WusicPlayer"),
                            QVector<QString>{QStringLiteral("theme")}, dark_palette());
    pm.register_builtin(&dark);
    ThemePluginGuard guard(&pm);

    const QVector<ThemeEntry> entries = ThemeManager::instance().themes();
    const QStringList style_keys      = QStyleFactory::keys();
    CHECK(entries.size() == style_keys.size() + 1);

    const ThemeEntry* fusion = find_entry(entries, ThemeKind::QtStyle, QStringLiteral("Fusion"));
    REQUIRE(fusion != nullptr);
    CHECK(fusion->name == QStringLiteral("Fusion"));
    CHECK(fusion->author == QStringLiteral("Qt"));
    CHECK_FALSE(fusion->is_dark);

    const ThemeEntry* builtin =
        find_entry(entries, ThemeKind::Builtin, QStringLiteral("wusic.theme.dark"));
    REQUIRE(builtin != nullptr);
    CHECK(builtin->name == QStringLiteral("Wusic Dark"));
    CHECK(builtin->author == QStringLiteral("WusicPlayer"));
    CHECK(builtin->is_dark);
}

TEST_CASE("ThemeManager: 无效主题不改变当前主题", "[theme]")
{
    const ThemeEntry before = ThemeManager::instance().current_entry();

    CHECK_FALSE(ThemeManager::instance().apply_theme(ThemeKind::QtStyle, QString()));
    CHECK_FALSE(
        ThemeManager::instance().apply_theme(ThemeKind::QtStyle, QStringLiteral("NoSuchStyle")));
    CHECK_FALSE(
        ThemeManager::instance().apply_theme(ThemeKind::Builtin, QStringLiteral("missing")));
    CHECK_FALSE(ThemeManager::instance().apply_theme(ThemeKind::WusicThemePlugin,
                                                     QStringLiteral("missing")));

    const ThemeEntry& after = ThemeManager::instance().current_entry();
    CHECK(after.kind == before.kind);
    CHECK(after.id == before.id);
    CHECK(after.name == before.name);
    CHECK(after.author == before.author);
    CHECK(after.is_dark == before.is_dark);
    CHECK(ThemeManager::instance().current_theme_name() == before.name);
}

TEST_CASE("ThemeService: 主题列表沿用统一模型并暴露类型 role", "[theme][service]")
{
    PluginManager pm;
    BuiltinThemePlugin dark(QStringLiteral("wusic.theme.dark"), QStringLiteral("Wusic Dark"),
                            QStringLiteral("1.0.0"), QStringLiteral("Built-in dark theme"),
                            QStringLiteral("WusicPlayer"),
                            QVector<QString>{QStringLiteral("theme")}, dark_palette());
    pm.register_builtin(&dark);
    ThemePluginGuard guard(&pm);

    ThemeService service;
    service.scan_themes();
    ThemeSettingsModel* model = service.model();
    REQUIRE(model != nullptr);

    const QVector<ThemeEntry> expected = ThemeManager::instance().themes();
    CHECK(model->entries().size() == expected.size());

    int builtin_row = -1;
    int fusion_row  = -1;
    for (int row = 0; row < model->rowCount(); ++row) {
        const QModelIndex name_idx = model->index(row, ThemeSettingsModel::ColName);
        const QString name         = model->data(name_idx).toString();
        const int kind             = model->data(name_idx, ThemeSettingsModel::RoleKind).toInt();
        if (name == QStringLiteral("Wusic Dark") && kind == static_cast<int>(ThemeKind::Builtin)) {
            builtin_row = row;
        }
        if (name == QStringLiteral("Fusion") && kind == static_cast<int>(ThemeKind::QtStyle)) {
            fusion_row = row;
        }
    }
    REQUIRE(builtin_row >= 0);
    REQUIRE(fusion_row >= 0);

    const QModelIndex builtin_source = model->index(builtin_row, ThemeSettingsModel::ColSource);
    CHECK(model->data(builtin_source).toString() == QStringLiteral("Builtin"));
    CHECK(model
              ->data(model->index(builtin_row, ThemeSettingsModel::ColName),
                     ThemeSettingsModel::RoleIsDark)
              .toBool());

    const QModelIndex fusion_source = model->index(fusion_row, ThemeSettingsModel::ColSource);
    CHECK(model->data(fusion_source).toString() == QStringLiteral("System"));
}
