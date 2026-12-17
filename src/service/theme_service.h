#pragma once

#include "core/theme/theme_manager.h"
#include "model/theme_settings_model.h"
#include <QObject>
#include <memory>

/// 主题服务——封装主题发现、应用逻辑，解耦 UI 与 ThemeManager。
class ThemeService : public QObject
{
    Q_OBJECT
public:
    using IconMode = ThemeManager::IconMode;

    explicit ThemeService(QObject* parent = nullptr);

    /// 扫描所有可用主题并更新模型
    void scan_themes();

    /// 应用模型中的第 row 行主题
    void apply_theme(int row);

    /// 获取模型（供 QTableView 绑定）
    [[nodiscard]] ThemeSettingsModel* model() const;

    /// 当前主题名称
    [[nodiscard]] static QString current_theme_name();

    /// 图标明暗模式
    [[nodiscard]] static IconMode icon_mode();
    static void set_icon_mode(IconMode mode);

    /// 扫描外部插件目录
    void rescan_external_plugins(const QString& dir);

signals:
    /// 当前主题变更（无论是外部触发还是本服务内切换）
    void sgn_current_theme_changed(const QString& name);

private:
    std::unique_ptr<ThemeSettingsModel> model_;
};
