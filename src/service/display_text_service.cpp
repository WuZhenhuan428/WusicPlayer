#include "service/display_text_service.h"

#include "core/config_manager/config_manager.h"
#include "core/utils/meta.hpp"

#include <QCoreApplication>
#include <QJsonObject>

DisplayTextService::DisplayTextService(QObject* parent) :
    QObject(parent), pattern_(default_pattern())
{
    recompute();
}

QString DisplayTextService::application_title()
{
    const QString name = QCoreApplication::applicationName();
    return name.isEmpty() ? QStringLiteral("WusicPlayer") : name;
}

QString DisplayTextService::default_pattern()
{
    return QStringLiteral("${title} - ${artist} - ") + application_title();
}

QStringList DisplayTextService::unknown_properties(const QString& pattern)
{
    return utils::meta::parse_pattern(pattern).unknown_properties;
}

bool DisplayTextService::set_pattern(const QString& pattern, QStringList* unknown_out)
{
    const QStringList unknown = unknown_properties(pattern);
    if (unknown_out != nullptr) {
        *unknown_out = unknown;
    }
    if (!unknown.isEmpty()) {
        return false;
    }

    // 空 pattern 合法: 运行时回退程序名
    pattern_ = pattern;
    recompute();

    // 立即落盘(不必等退出): 设置属于显式用户动作
    ConfigManager::get_instance().write_sub_config(config_sub_key(), save_to_json());
    emit sgn_pattern_changed(pattern_);
    return true;
}

void DisplayTextService::update_meta(const TrackMetaData& meta)
{
    meta_     = meta;
    has_meta_ = true;
    recompute();
}

void DisplayTextService::refresh()
{
    recompute();
}

QString DisplayTextService::preview(const QString& pattern) const
{
    if (!has_meta_) {
        return format(pattern, TrackMetaData{});
    }
    return format(pattern, meta_);
}

QString DisplayTextService::format(const QString& pattern, const TrackMetaData& meta) const
{
    const QString text = utils::meta::format_pattern(QStringView(pattern), meta).trimmed();
    // 空 pattern / 全部属性为空 → 回退程序名, 避免窗口标题变成空白
    return text.isEmpty() ? application_title() : text;
}

void DisplayTextService::recompute()
{
    const QString text = has_meta_ ? format(pattern_, meta_) : application_title();
    if (text == display_text_) {
        return;
    }
    display_text_ = text;
    emit sgn_display_text_changed(display_text_);
}

void DisplayTextService::load_from_json(const QJsonObject& json)
{
    // ConfigManager::load_all() 传整个配置根(需按 sub_key 取子对象);
    // 直接传子对象(测试/手动载入)同样支持。
    const QJsonObject sub =
        json.contains(config_sub_key()) ? json.value(config_sub_key()).toObject() : json;

    // 缺键(首次运行/旧配置) → 默认 pattern
    if (!sub.contains(QStringLiteral("pattern"))) {
        pattern_ = default_pattern();
        recompute();
        return;
    }
    const QString stored = sub.value("pattern").toString();
    if (unknown_properties(stored).isEmpty()) {
        pattern_ = stored;
    } else {
        // 历史配置里的未知属性: 回退默认, 避免每次启动都显示字面量占位符
        pattern_ = default_pattern();
    }
    recompute();
}

QJsonObject DisplayTextService::save_to_json()
{
    QJsonObject obj;
    obj["pattern"] = pattern_;
    return obj;
}

QString DisplayTextService::config_sub_key() const
{
    return "display_text";
}
