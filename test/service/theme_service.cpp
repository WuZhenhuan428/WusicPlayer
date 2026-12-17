#include "service/theme_service.h"
#include "core/plugin_manager/plugin_manager.h"
#include "core/theme/builtin/builtin_theme_ids.h"
#include "core/theme/builtin/builtin_theme_plugin.h"
#include "core/theme/builtin/wusic_dark_palette.h"
#include "core/theme/builtin/wusic_light_palette.h"
#include "core/theme/theme_manager.h"
#include "model/theme_settings_model.h"

#include <QStyleFactory>

#include <utility>

#include <catch2/catch_test_macros.hpp>

namespace
{
class ThemePluginGuard
{
public:
    explicit ThemePluginGuard(PluginManager* manager)
    {
        ThemeManager::instance().reset_for_tests();
        ThemeManager::instance().set_plugin_manager(manager);
    }
    ~ThemePluginGuard()
    {
        ThemeManager::instance().reset_for_tests();
    }
    ThemePluginGuard(const ThemePluginGuard&)            = delete;
    ThemePluginGuard& operator=(const ThemePluginGuard&) = delete;
};

class ThemeApplierGuard
{
public:
    explicit ThemeApplierGuard(ThemeManager::ThemeApplier applier)
    {
        ThemeManager::instance().set_theme_applier(std::move(applier));
    }
    ~ThemeApplierGuard()
    {
        ThemeManager::instance().set_theme_applier(nullptr);
    }
    ThemeApplierGuard(const ThemeApplierGuard&)            = delete;
    ThemeApplierGuard& operator=(const ThemeApplierGuard&) = delete;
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

int find_index(const QVector<ThemeEntry>& entries, ThemeKind kind, const QString& id)
{
    for (int i = 0; i < entries.size(); ++i) {
        if (entries.at(i).kind == kind && entries.at(i).id == id) {
            return i;
        }
    }
    return -1;
}

class CountingThemePlugin final : public BuiltinThemePlugin
{
public:
    using BuiltinThemePlugin::BuiltinThemePlugin;

    [[nodiscard]] ThemePalette create_palette() const override
    {
        ++create_palette_calls;
        return BuiltinThemePlugin::create_palette();
    }

    mutable int create_palette_calls = 0;
};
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

    const QModelIndex builtin_source = model->index(builtin_row, ThemeSettingsModel::ColType);
    CHECK(model->data(builtin_source).toString() == QStringLiteral("Builtin"));
    CHECK(model
              ->data(model->index(builtin_row, ThemeSettingsModel::ColName),
                     ThemeSettingsModel::RoleIsDark)
              .toBool());

    const QModelIndex fusion_source = model->index(fusion_row, ThemeSettingsModel::ColType);
    CHECK(model->data(fusion_source).toString() == QStringLiteral("Qt Style"));
}

namespace
{
QJsonObject theme_config(const QString& kind, const QString& id, const QString& icon_mode = {})
{
    QJsonObject theme;
    if (!kind.isNull()) {
        theme["kind"] = kind;
    }
    if (!id.isNull()) {
        theme["id"] = id;
    }
    if (!icon_mode.isEmpty()) {
        theme["icon_mode"] = icon_mode;
    }
    QJsonObject root;
    root["theme"] = theme;
    return root;
}

struct BuiltinThemeFixture
{
    PluginManager pm;
    BuiltinThemePlugin dark{QStringLiteral("wusic.theme.dark"),
                            QStringLiteral("Wusic Dark"),
                            QStringLiteral("1.0.0"),
                            QStringLiteral("Built-in dark theme"),
                            QStringLiteral("WusicPlayer"),
                            QVector<QString>{QStringLiteral("theme")},
                            dark_palette()};
    BuiltinThemePlugin light{QStringLiteral("wusic.theme.light"),
                             QStringLiteral("Wusic Light"),
                             QStringLiteral("1.0.0"),
                             QStringLiteral("Built-in light theme"),
                             QStringLiteral("WusicPlayer"),
                             QVector<QString>{QStringLiteral("theme")},
                             light_palette()};
    ThemePluginGuard guard{&pm};

    BuiltinThemeFixture()
    {
        pm.register_builtin(&dark);
        pm.register_builtin(&light);
    }
};
} // namespace

TEST_CASE("ThemeManager: 配置只解析选择, 由调用方在组合根就绪后应用", "[theme]")
{
    BuiltinThemeFixture fixture;
    const ThemeEntry before = ThemeManager::instance().current_entry();

    ThemeManager::instance().load_from_json(theme_config(
        QStringLiteral("builtin"), QStringLiteral("wusic.theme.light"), QStringLiteral("dark")));

    CHECK(ThemeManager::instance().icon_mode() == ThemeManager::IconMode::IconDark);
    const auto resolved = ThemeManager::instance().resolve_stored_theme();
    REQUIRE(resolved.has_value());
    CHECK(resolved->kind == ThemeKind::Builtin);
    CHECK(resolved->id == QStringLiteral("wusic.theme.light"));

    // 仅加载配置不应直接改变当前主题
    const ThemeEntry& after = ThemeManager::instance().current_entry();
    CHECK(after.kind == before.kind);
    CHECK(after.id == before.id);
}

TEST_CASE("ThemeManager: 缺失/损坏或不可用主题回退内建默认主题", "[theme]")
{
    BuiltinThemeFixture fixture;

    const QJsonObject old_format;
    QJsonObject old_root;
    old_root["theme"] = QJsonObject{{QStringLiteral("source"), QStringLiteral("system")},
                                    {QStringLiteral("name"), QStringLiteral("Fusion")}};

    const QVector<QJsonObject> cases = {
        old_format,
        old_root,
        theme_config(QStringLiteral("bad_kind"), QStringLiteral("whatever")),
        theme_config(QStringLiteral("qt_style"), QStringLiteral("NoSuchStyle")),
        theme_config(QStringLiteral("theme_plugin"), QStringLiteral("NoSuchPlugin")),
        theme_config(QStringLiteral("builtin"), QStringLiteral("NoSuchBuiltin")),
    };
    for (const QJsonObject& root : cases) {
        ThemeManager::instance().load_from_json(root);
        const auto resolved = ThemeManager::instance().resolve_stored_theme();
        REQUIRE(resolved.has_value());
        CHECK(resolved->kind == ThemeKind::Builtin);
        CHECK(resolved->id == QStringLiteral("wusic.theme.dark"));
    }
}

TEST_CASE("ThemeManager: 无内建主题时回退解析返回空", "[theme]")
{
    PluginManager pm;
    ThemePluginGuard guard(&pm);

    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("theme_plugin"), QStringLiteral("missing")));
    CHECK_FALSE(ThemeManager::instance().resolve_stored_theme().has_value());
    // 无 QApplication 时跳过应用, 不改变当前主题
    CHECK_FALSE(ThemeManager::instance().apply_stored_theme());
}

TEST_CASE("ThemeManager: 内置主题列表顺序稳定且回退优先深色", "[theme]")
{
    BuiltinThemeFixture fixture;

    const QVector<ThemeEntry> entries = ThemeManager::instance().themes();
    const int dark_index  = find_index(entries, ThemeKind::Builtin,
                                       QString::fromLatin1(wusic::theme::builtin::kDarkThemeId));
    const int light_index = find_index(entries, ThemeKind::Builtin,
                                       QString::fromLatin1(wusic::theme::builtin::kLightThemeId));
    REQUIRE(dark_index >= 0);
    REQUIRE(light_index >= 0);
    CHECK(dark_index < light_index);
}

TEST_CASE("ThemeManager: 缺少深色内置主题时回退到其余内置主题", "[theme]")
{
    PluginManager pm;
    BuiltinThemePlugin light(QString::fromLatin1(wusic::theme::builtin::kLightThemeId),
                             QStringLiteral("Wusic Light"), QStringLiteral("1.0.0"),
                             QStringLiteral("Built-in light theme"), QStringLiteral("WusicPlayer"),
                             QVector<QString>{QStringLiteral("theme")}, light_palette());
    ThemePluginGuard guard(&pm);
    pm.register_builtin(&light);

    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("bad_kind"), QStringLiteral("whatever")));
    const auto resolved = ThemeManager::instance().resolve_stored_theme();
    REQUIRE(resolved.has_value());
    CHECK(resolved->kind == ThemeKind::Builtin);
    CHECK(resolved->id == QString::fromLatin1(wusic::theme::builtin::kLightThemeId));
}

TEST_CASE("ThemeManager: 插件主题采样与配置解析只执行一次", "[theme]")
{
    PluginManager pm;
    CountingThemePlugin counting(
        QStringLiteral("com.wusicplayer.theme.counting"), QStringLiteral("Counting Theme"),
        QStringLiteral("1.0.0"), QStringLiteral("Counting palette test"),
        QStringLiteral("WusicPlayer"), QVector<QString>{QStringLiteral("theme")}, dark_palette());
    ThemePluginGuard guard(&pm);
    pm.register_builtin(&counting);

    ThemeManager::instance().load_from_json(theme_config(QStringLiteral("builtin"), counting.id()));

    const auto resolved = ThemeManager::instance().resolve_stored_theme();
    REQUIRE(resolved.has_value());
    CHECK(resolved->id == counting.id());
    CHECK(counting.create_palette_calls == 1);

    ThemeApplierGuard applier([](const ThemeSpec&) { return true; });
    CHECK(ThemeManager::instance().apply_stored_theme());
    CHECK(counting.create_palette_calls == 1);

    const QVector<ThemeEntry> entries = ThemeManager::instance().themes();
    CHECK(find_entry(entries, ThemeKind::Builtin, counting.id()) != nullptr);
    CHECK(counting.create_palette_calls == 1);
}

TEST_CASE("ThemeManager: 图标模式变更使用独立信号", "[theme]")
{
    auto& manager     = ThemeManager::instance();
    const auto before = manager.icon_mode();
    const auto target = before == ThemeManager::IconMode::IconDark
                            ? ThemeManager::IconMode::IconLight
                            : ThemeManager::IconMode::IconDark;
    int theme_changed = 0;
    int icon_changed  = 0;
    const auto conn1  = QObject::connect(&manager, &ThemeManager::sgn_theme_changed, &manager,
                                         [&theme_changed]() { ++theme_changed; });
    const auto conn2  = QObject::connect(&manager, &ThemeManager::sgn_icon_mode_changed, &manager,
                                         [&icon_changed]() { ++icon_changed; });

    manager.set_icon_mode(target);
    CHECK(manager.icon_mode() == target);
    CHECK(icon_changed == 1);
    CHECK(theme_changed == 0);

    manager.set_icon_mode(target);
    CHECK(icon_changed == 1);

    manager.set_icon_mode(before);
    CHECK(icon_changed == 2);
    CHECK(theme_changed == 0);

    QObject::disconnect(conn1);
    QObject::disconnect(conn2);
}

TEST_CASE("ThemeService: 图标模式读写委托给 ThemeManager", "[theme][service]")
{
    const auto before = ThemeService::icon_mode();
    const auto target = before == ThemeManager::IconMode::IconDark
                            ? ThemeManager::IconMode::IconLight
                            : ThemeManager::IconMode::IconDark;

    ThemeService::set_icon_mode(target);
    CHECK(ThemeService::icon_mode() == target);

    ThemeService::set_icon_mode(before);
    CHECK(ThemeService::icon_mode() == before);
}

TEST_CASE("ThemeManager: 配置主题应用失败时回退内建主题", "[theme]")
{
    BuiltinThemeFixture fixture;

    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("qt_style"), QStringLiteral("Fusion")));

    QVector<ThemeSpec> attempts;
    ThemeApplierGuard guard([&attempts](const ThemeSpec& spec) {
        attempts.push_back(spec);
        return spec.entry.kind != ThemeKind::QtStyle;
    });

    CHECK(ThemeManager::instance().apply_stored_theme());
    REQUIRE(attempts.size() == 2);
    CHECK(attempts.at(0).entry.kind == ThemeKind::QtStyle);
    CHECK(attempts.at(0).entry.id == QStringLiteral("Fusion"));
    CHECK(attempts.at(1).entry.kind == ThemeKind::Builtin);
    CHECK(attempts.at(1).entry.id == QStringLiteral("wusic.theme.dark"));

    const ThemeEntry& current = ThemeManager::instance().current_entry();
    CHECK(current.kind == ThemeKind::Builtin);
    CHECK(current.id == QStringLiteral("wusic.theme.dark"));
}

TEST_CASE("ThemeManager: 配置主题应用成功时不再尝试内建回退", "[theme]")
{
    BuiltinThemeFixture fixture;

    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("qt_style"), QStringLiteral("Fusion")));

    QVector<ThemeSpec> attempts;
    ThemeApplierGuard guard([&attempts](const ThemeSpec& spec) {
        attempts.push_back(spec);
        return true;
    });

    CHECK(ThemeManager::instance().apply_stored_theme());
    REQUIRE(attempts.size() == 1);
    CHECK(attempts.first().entry.kind == ThemeKind::QtStyle);
    CHECK(attempts.first().entry.id == QStringLiteral("Fusion"));
    CHECK(ThemeManager::instance().current_entry().id == QStringLiteral("Fusion"));
}

TEST_CASE("ThemeManager: 所有候选主题应用失败时保持当前主题", "[theme]")
{
    BuiltinThemeFixture fixture;
    const ThemeEntry before = ThemeManager::instance().current_entry();

    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("qt_style"), QStringLiteral("Fusion")));

    ThemeApplierGuard guard([](const ThemeSpec&) { return false; });

    CHECK_FALSE(ThemeManager::instance().apply_stored_theme());
    const ThemeEntry& after = ThemeManager::instance().current_entry();
    CHECK(after.kind == before.kind);
    CHECK(after.id == before.id);
}

TEST_CASE("ThemeManager: 持久化使用 kind 与 id 且不再写旧字段", "[theme]")
{
    BuiltinThemeFixture fixture;
    ThemeManager::instance().load_from_json(
        theme_config(QStringLiteral("qt_style"), QStringLiteral("Fusion")));
    ThemeApplierGuard guard([](const ThemeSpec&) { return true; });
    REQUIRE(ThemeManager::instance().apply_stored_theme());

    const QJsonObject saved = ThemeManager::instance().save_to_json();
    CHECK(saved.value("kind").toString() == QStringLiteral("qt_style"));
    CHECK(saved.value("id").toString() == QStringLiteral("Fusion"));
    CHECK(saved.contains("icon_mode"));
    CHECK_FALSE(saved.contains("source"));
    CHECK_FALSE(saved.contains("name"));
}
