#include "service/theme_service.h"

#include "core/config_manager/config_manager.h"
#include "core/theme/theme_manager.h"
#include "model/theme_settings_model.h"

namespace
{
void persist_theme()
{
    ConfigManager::get_instance().write_sub_config(ThemeManager::instance().config_sub_key(),
                                                   ThemeManager::instance().save_to_json());
}
} // namespace

ThemeService::ThemeService(QObject* parent) :
    QObject(parent), model_(std::make_unique<ThemeSettingsModel>(this))
{
    // 监听外部主题变更（如其他地方调用了 applyXxxTheme）
    connect(&ThemeManager::instance(), &ThemeManager::sgn_theme_changed, this, [this]() {
        emit sgn_current_theme_changed(ThemeManager::instance().current_theme_name());
    });
}

void ThemeService::scan_themes()
{
    model_->set_entries(ThemeManager::instance().themes());
}

void ThemeService::apply_theme(int row)
{
    const auto& entries = model_->entries();
    if (row < 0 || row >= entries.size()) {
        return;
    }

    const auto& entry = entries.at(row);
    // apply_theme 成功后 ThemeManager 会发 sgn_theme_changed, 由构造时连接转发到本信号
    if (ThemeManager::instance().apply_theme(entry.kind, entry.id)) {
        persist_theme(); // 用户显式选择主题: 立即写入配置, 避免异常退出丢失
    }
}

ThemeSettingsModel* ThemeService::model() const
{
    return model_.get();
}

QString ThemeService::current_theme_name()
{
    return ThemeManager::instance().current_theme_name();
}

ThemeService::IconMode ThemeService::icon_mode()
{
    return ThemeManager::instance().icon_mode();
}

void ThemeService::set_icon_mode(IconMode mode)
{
    auto& manager = ThemeManager::instance();
    if (manager.icon_mode() == mode) {
        return;
    }
    manager.set_icon_mode(mode);
    persist_theme(); // 图标模式属于用户设置, 与主题选择一样立即写入配置
}

void ThemeService::rescan_external_plugins(const QString& dir)
{
    ThemeManager::instance().scan_external_plugins(dir);
    scan_themes(); // 刷新模型
}
