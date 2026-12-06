#include "service/command/binding_store.h"

#include <QJsonArray>

namespace wusic::commands
{

void BindingStore::set_defaults(const QVector<CommandSpec>& specs)
{
    for (const CommandSpec& spec : specs) {
        defaults_.insert(spec.id, CommandBinding{spec.default_key, true});
    }
}

bool BindingStore::contains(const QString& id) const
{
    return defaults_.contains(id) || overrides_.contains(id);
}

CommandBinding BindingStore::binding(const QString& id) const
{
    const auto overridden = overrides_.constFind(id);
    if (overridden != overrides_.constEnd()) {
        return overridden.value();
    }
    return defaults_.value(id, CommandBinding{});
}

bool BindingStore::set_key(const QString& id, const QKeySequence& key)
{
    if (!contains(id)) {
        return false;
    }
    CommandBinding current = binding(id);
    current.key            = key;
    overrides_.insert(id, current);
    return true;
}

bool BindingStore::set_enabled(const QString& id, bool enabled)
{
    if (!contains(id)) {
        return false;
    }
    CommandBinding current = binding(id);
    current.enabled        = enabled;
    overrides_.insert(id, current);
    return true;
}

void BindingStore::reset_to_defaults()
{
    overrides_.clear();
}

void BindingStore::load_from_json(const QJsonObject& json)
{
    // ConfigManager 传入的是配置根对象; 同时兼容"已展开的子对象"形式
    QJsonObject sub = json.value(config_sub_key()).toObject();
    if (sub.isEmpty()) {
        sub = json;
    }

    const QJsonArray arr = sub.value(QStringLiteral("bindings")).toArray();
    overrides_.clear();
    for (const auto& value : arr) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject item = value.toObject();
        const QString id       = item.value(QStringLiteral("action_id")).toString();
        if (id.isEmpty() || !contains(id)) {
            continue; // 已从代码中移除的命令: 直接丢弃(不做兼容层)
        }
        CommandBinding binding;
        binding.key     = QKeySequence::fromString(item.value(QStringLiteral("key")).toString(),
                                                   QKeySequence::PortableText);
        binding.enabled = item.value(QStringLiteral("enabled")).toBool(true);
        overrides_.insert(id, binding);
    }
}

QJsonObject BindingStore::save_to_json()
{
    QJsonArray arr;
    for (auto it = overrides_.constBegin(); it != overrides_.constEnd(); ++it) {
        QJsonObject item;
        item[QStringLiteral("action_id")] = it.key();
        item[QStringLiteral("key")]       = it->key.toString(QKeySequence::PortableText);
        item[QStringLiteral("enabled")]   = it->enabled;
        arr.append(item);
    }

    QJsonObject obj;
    obj[QStringLiteral("bindings")] = arr;
    return obj;
}

QString BindingStore::config_sub_key() const
{
    return QStringLiteral("shortcuts");
}

} // namespace wusic::commands
